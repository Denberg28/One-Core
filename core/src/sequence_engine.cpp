#include "sequence_engine.h"

#include <cmath>

namespace onecore {

namespace {
constexpr float kServoArriveTolDeg = 1.5f;
}  // namespace

SequenceEngine::SequenceEngine() { clear(); }

float SequenceEngine::clampf(float v, float lo, float hi) {
  if (!std::isfinite(v)) return lo;
  if (v < lo) return lo;
  if (v > hi) return hi;
  return v;
}

void SequenceEngine::clear() {
  count_ = 0;
  status_ = SequenceStatus{};
  step_start_ms_ = 0;
}

/* Sequential Control — Load & validate sequence steps
   Rejects empty or oversized lists and clamps per-step timeouts to SEQ_MAX_STEP_TIMEOUT_MS. */
bool SequenceEngine::loadSteps(const SequenceStep* steps, uint8_t count) {
  if (steps == nullptr || count == 0 || count > SEQ_MAX_STEPS) {
    return false;
  }
  stop();
  count_ = count;
  for (uint8_t i = 0; i < count; ++i) {
    steps_[i] = steps[i];
    if (steps_[i].timeout_ms == 0) {
      steps_[i].timeout_ms = SEQ_DEFAULT_STEP_TIMEOUT_MS;
    } else if (steps_[i].timeout_ms > SEQ_MAX_STEP_TIMEOUT_MS) {
      steps_[i].timeout_ms = SEQ_MAX_STEP_TIMEOUT_MS;
    }
  }
  status_.total_steps = count_;
  status_.current_step = 0;
  status_.completed = false;
  status_.timed_out = false;
  return true;
}

bool SequenceEngine::start(uint32_t now_ms) {
  if (count_ == 0) return false;
  status_.active = true;
  status_.completed = false;
  status_.timed_out = false;
  status_.current_step = 0;
  status_.total_steps = count_;
  status_.step_elapsed_ms = 0;
  step_start_ms_ = now_ms;
  return true;
}

void SequenceEngine::stop() {
  status_.active = false;
  status_.step_elapsed_ms = 0;
}

void SequenceEngine::advanceStep(uint32_t now_ms) {
  ++status_.current_step;
  step_start_ms_ = now_ms;
  status_.step_elapsed_ms = 0;
  if (status_.current_step >= count_) {
    status_.active = false;
    status_.completed = true;
  }
}

/* Sequential Control — Step evaluator
   Evaluates completion predicates and step timeouts deterministically on each 50 Hz tick. */
ActuatorCommand SequenceEngine::tick(uint32_t now_ms,
                                     const ActuatorOutput& current_out,
                                     const SensorFiltered& sensors,
                                     const TrackerState& tracker,
                                     const IntentPrediction& intent,
                                     bool& out_use_tracker,
                                     bool& out_track_approach) {
  ActuatorCommand cmd;
  cmd.pan_deg = current_out.pan_deg;
  cmd.tilt_deg = current_out.tilt_deg;
  cmd.tt_left = 0.0f;
  cmd.tt_right = 0.0f;
  out_use_tracker = false;
  out_track_approach = false;

  if (!status_.active || status_.current_step >= count_) {
    return cmd;
  }

  const SequenceStep& s = steps_[status_.current_step];
  const uint32_t elapsed = now_ms - step_start_ms_;
  status_.step_elapsed_ms = elapsed;

  switch (s.op) {
    case SequenceOp::NOP: {
      advanceStep(now_ms);
      break;
    }

    case SequenceOp::MOVE_SERVO: {
      const float target_pan = clampf(s.p1, SERVO_PAN_MIN_DEG, SERVO_PAN_MAX_DEG);
      const float target_tilt =
          clampf(s.p2, SERVO_TILT_MIN_DEG, SERVO_TILT_MAX_DEG);
      cmd.pan_deg = target_pan;
      cmd.tilt_deg = target_tilt;
      const bool arrived =
          (std::fabs(current_out.pan_deg - target_pan) <= kServoArriveTolDeg) &&
          (std::fabs(current_out.tilt_deg - target_tilt) <= kServoArriveTolDeg);
      if (arrived) {
        advanceStep(now_ms);
      } else if (elapsed >= s.timeout_ms) {
        status_.active = false;
        status_.timed_out = true;
      }
      break;
    }

    case SequenceOp::DRIVE_TT: {
      // Runs TT motors for timeout_ms duration, then automatically transitions to coast.
      if (elapsed >= s.timeout_ms) {
        cmd.tt_left = 0.0f;
        cmd.tt_right = 0.0f;
        advanceStep(now_ms);
      } else {
        // Hard obstacle safety stop on forward motion inside TRACK_MIN_SAFE_DIST_CM.
        float left = clampf(s.p1, -TT_MAX_DUTY, TT_MAX_DUTY);
        float right = clampf(s.p2, -TT_MAX_DUTY, TT_MAX_DUTY);
        if ((left > 0.0f || right > 0.0f) &&
            sensors.distance_cm <= TRACK_MIN_SAFE_DIST_CM) {
          left = 0.0f;
          right = 0.0f;
        }
        cmd.tt_left = left;
        cmd.tt_right = right;
      }
      break;
    }

    case SequenceOp::TRACK_TARGET: {
      out_use_tracker = true;
      out_track_approach = (s.p2 >= 0.5f);
      const uint32_t req_lock_ms =
          (s.p1 > 0.0f) ? static_cast<uint32_t>(s.p1) : TRACK_LOCK_HOLD_MS;
      if (tracker.locked && tracker.lock_duration_ms >= req_lock_ms) {
        advanceStep(now_ms);
      } else if (elapsed >= s.timeout_ms) {
        status_.active = false;
        status_.timed_out = true;
      }
      break;
    }

    case SequenceOp::WAIT_MS: {
      const uint32_t wait_target =
          (s.p1 > 0.0f) ? static_cast<uint32_t>(s.p1) : s.timeout_ms;
      if (elapsed >= wait_target) {
        advanceStep(now_ms);
      }
      break;
    }

    case SequenceOp::WAIT_SENSOR_LT: {
      if (sensors.distance_cm <= s.p1) {
        advanceStep(now_ms);
      } else if (elapsed >= s.timeout_ms) {
        status_.active = false;
        status_.timed_out = true;
      }
      break;
    }

    case SequenceOp::WAIT_INTENT: {
      const int8_t target_class = static_cast<int8_t>(s.p1);
      const float min_conf =
          (s.p2 > 0.0f) ? clampf(s.p2, 0.1f, 0.99f) : LEARN_MIN_CONFIDENCE;
      if (intent.class_id == target_class && intent.confidence >= min_conf) {
        advanceStep(now_ms);
      } else if (elapsed >= s.timeout_ms) {
        status_.active = false;
        status_.timed_out = true;
      }
      break;
    }
  }

  return cmd;
}

void SequenceEngine::exportTo(PersistedBrainState& out) const {
  out.sequence_count = count_;
  for (uint8_t i = 0; i < count_ && i < SEQ_MAX_STEPS; ++i) {
    out.sequence_steps[i] = steps_[i];
  }
}

bool SequenceEngine::importFrom(const PersistedBrainState& in) {
  if (in.magic != 0x4F4E4543 ||
      (in.schema_version != 1 && in.schema_version != 2)) {
    return false;
  }
  if (in.sequence_count == 0) {
    clear();
    return true;
  }
  if (in.sequence_count > SEQ_MAX_STEPS) return false;
  return loadSteps(in.sequence_steps, in.sequence_count);
}

}  // namespace onecore
