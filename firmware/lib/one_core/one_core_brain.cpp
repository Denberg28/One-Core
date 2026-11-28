#include "one_core_brain.h"

#include <cstdio>
#include <cstring>

namespace onecore {

OneCoreBrain::OneCoreBrain() = default;

void OneCoreBrain::init(uint32_t now_ms, PersistenceBackend* storage) {
  storage_ = storage;
  filter_.reset();
  tracker_.reset();
  learner_.resetAll();
  sequencer_.clear();
  safety_.init(now_ms);
  last_tick_ms_ = now_ms;
  has_ticked_ = false;
  direct_cmd_ = ActuatorCommand{};
  track_approach_enabled_ = false;

  // Attempt to restore verified local brain state (learned intents, trim, sequence).
  if (storage_ != nullptr) {
    PersistedBrainState saved;
    if (storage_->load(saved) && saved.magic == 0x4F4E4543 &&
        saved.schema_version == 1 && saved.crc16 == computeStateCrc(saved)) {
      learner_.importFrom(saved);
      sequencer_.importFrom(saved);
    }
  }
}

bool OneCoreBrain::persistCurrentState() {
  if (storage_ == nullptr) return false;
  PersistedBrainState state;
  state.magic = 0x4F4E4543;
  state.schema_version = 1;
  learner_.exportTo(state);
  sequencer_.exportTo(state);
  state.crc16 = computeStateCrc(state);
  return storage_->save(state);
}

/* Protocol — Frame dispatch & authority/state enforcement */
size_t OneCoreBrain::handleFrame(const char* frame, size_t len, uint32_t now_ms,
                                 char* resp_buf, size_t resp_cap) {
  ParsedCommand cmd;
  const NackCode parse_rc = parseFrame(frame, len, cmd);
  if (parse_rc != NackCode::OK) {
    return formatNack(resp_buf, resp_cap, cmd.seq, parse_rc, "frame rejected");
  }

  // E-STOP is always honored immediately from ANY source regardless of authority or seq.
  if (cmd.type == CommandType::ESTOP) {
    sequencer_.stop();
    tracker_.reset();
    safety_.triggerEstop(now_ms);
    return formatAck(resp_buf, resp_cap, cmd.seq, "estop", safety_.state(),
                     "failsafe engaged");
  }

  // Authority claim / explicit takeover
  if (cmd.type == CommandType::HELLO || cmd.type == CommandType::TAKEOVER) {
    const bool takeover = (cmd.type == CommandType::TAKEOVER);
    const NackCode rc =
        safety_.claimAuthority(cmd.src, cmd.seq, now_ms, takeover);
    if (rc != NackCode::OK) {
      return formatNack(resp_buf, resp_cap, cmd.seq, rc,
                        "authority held by another client");
    }
    sequencer_.stop();
    return formatAck(resp_buf, resp_cap, cmd.seq,
                     takeover ? "takeover" : "hello", safety_.state(),
                     safety_.authority());
  }

  // Status query is read-only and allowed from any client without changing authority.
  if (cmd.type == CommandType::STATUS) {
    const TelemetrySnapshot snap = snapshot(now_ms);
    return formatTelemetry(resp_buf, resp_cap, snap);
  }

  // All remaining commands require active authority and monotonic seq.
  // Only actual direct motion (`cmd`) refreshes motion command freshness (`last_cmd_ms`).
  const bool refreshes_motion = (cmd.type == CommandType::CMD);
  const NackCode auth_rc =
      safety_.validateAuthorized(cmd.src, cmd.seq, now_ms, refreshes_motion);
  if (auth_rc != NackCode::OK) {
    return formatNack(resp_buf, resp_cap, cmd.seq, auth_rc,
                      auth_rc == NackCode::STALE_SEQ ? "stale seq"
                                                     : "unauthorized");
  }

  switch (cmd.type) {
    case CommandType::PING:
      return formatAck(resp_buf, resp_cap, cmd.seq, "ping", safety_.state());

    case CommandType::ARM: {
      const NackCode rc = safety_.arm(now_ms);
      if (rc != NackCode::OK) {
        return formatNack(resp_buf, resp_cap, cmd.seq, rc, "cannot arm");
      }
      return formatAck(resp_buf, resp_cap, cmd.seq, "arm", safety_.state());
    }

    case CommandType::DISARM: {
      sequencer_.stop();
      tracker_.reset();
      direct_cmd_.tt_left = 0.0f;
      direct_cmd_.tt_right = 0.0f;
      const NackCode rc = safety_.disarm(now_ms);
      if (rc != NackCode::OK) {
        return formatNack(resp_buf, resp_cap, cmd.seq, rc, "cannot disarm");
      }
      return formatAck(resp_buf, resp_cap, cmd.seq, "disarm", safety_.state());
    }

    case CommandType::CLEAR_FAULT: {
      const NackCode rc = safety_.clearFault(now_ms, last_sensors_);
      if (rc != NackCode::OK) {
        return formatNack(resp_buf, resp_cap, cmd.seq, rc,
                          "fault still active");
      }
      return formatAck(resp_buf, resp_cap, cmd.seq, "clear_fault",
                       safety_.state());
    }

    case CommandType::MODE: {
      if (cmd.mode != ControlMode::SEQUENCE) {
        sequencer_.stop();
      }
      if (cmd.mode == ControlMode::TRACK) {
        tracker_.reset();
      }
      const NackCode rc = safety_.setMode(cmd.mode, now_ms);
      if (rc != NackCode::OK) {
        return formatNack(resp_buf, resp_cap, cmd.seq, rc, "mode rejected");
      }
      return formatAck(resp_buf, resp_cap, cmd.seq, "mode", safety_.state());
    }

    case CommandType::CMD: {
      if (safety_.state() == SystemState::ARMED) {
        safety_.setMode(ControlMode::DIRECT, now_ms);
      }
      if (safety_.state() != SystemState::ACTIVE_DIRECT) {
        return formatNack(resp_buf, resp_cap, cmd.seq, NackCode::INVALID_STATE,
                          "must be armed/direct");
      }
      direct_cmd_.pan_deg = cmd.pan_deg;
      direct_cmd_.tilt_deg = cmd.tilt_deg;
      direct_cmd_.tt_left = cmd.tt_left;
      direct_cmd_.tt_right = cmd.tt_right;
      return formatAck(resp_buf, resp_cap, cmd.seq, "cmd", safety_.state());
    }

    case CommandType::TARGET: {
      TargetObservation obs;
      obs.err_x = cmd.target_x;
      obs.err_y = cmd.target_y;
      obs.distance_cm = cmd.target_dist_cm;
      obs.confidence = cmd.target_conf;
      obs.timestamp_ms = now_ms;
      obs.valid = true;
      track_approach_enabled_ = cmd.track_approach;
      tracker_.ingestObservation(obs, now_ms);
      return formatAck(resp_buf, resp_cap, cmd.seq, "target", safety_.state());
    }

    case CommandType::LEARN_SAMPLE: {
      const float* feat =
          cmd.learn_use_live ? last_sensors_.features : cmd.learn_features;
      const bool ok = learner_.teachIntent(cmd.learn_class, feat, cmd.pan_deg,
                                           cmd.tilt_deg, cmd.learn_tt_speed);
      if (!ok) {
        return formatNack(resp_buf, resp_cap, cmd.seq, NackCode::OUT_OF_RANGE,
                          "invalid class");
      }
      return formatAck(resp_buf, resp_cap, cmd.seq, "learn_sample",
                       safety_.state());
    }

    case CommandType::LEARN_RESET: {
      if (cmd.learn_reset_all) {
        learner_.resetAll();
      } else {
        learner_.resetAdaptiveParams();
      }
      return formatAck(resp_buf, resp_cap, cmd.seq, "learn_reset",
                       safety_.state());
    }

    case CommandType::SEQ_UPLOAD: {
      if (!sequencer_.loadSteps(cmd.seq_steps, cmd.seq_step_count)) {
        return formatNack(resp_buf, resp_cap, cmd.seq,
                          NackCode::CAPACITY_EXCEEDED, "invalid sequence");
      }
      return formatAck(resp_buf, resp_cap, cmd.seq, "seq_upload",
                       safety_.state());
    }

    case CommandType::SEQ_START: {
      if (safety_.state() == SystemState::IDLE_SAFE ||
          safety_.state() == SystemState::FAILSAFE ||
          safety_.state() == SystemState::BOOT) {
        return formatNack(resp_buf, resp_cap, cmd.seq, NackCode::INVALID_STATE,
                          "arm before sequence");
      }
      if (!sequencer_.start(now_ms)) {
        return formatNack(resp_buf, resp_cap, cmd.seq, NackCode::INVALID_STATE,
                          "no steps loaded");
      }
      safety_.setMode(ControlMode::SEQUENCE, now_ms);
      return formatAck(resp_buf, resp_cap, cmd.seq, "seq_start",
                       safety_.state());
    }

    case CommandType::SEQ_STOP: {
      sequencer_.stop();
      if (safety_.state() == SystemState::ACTIVE_SEQUENCE) {
        safety_.returnToArmed(now_ms);
      }
      return formatAck(resp_buf, resp_cap, cmd.seq, "seq_stop",
                       safety_.state());
    }

    case CommandType::SAVE_PROFILE: {
      const bool saved = persistCurrentState();
      return formatAck(resp_buf, resp_cap, cmd.seq, "save_profile",
                       safety_.state(), saved ? "saved" : "no_storage");
    }

    default:
      return formatNack(resp_buf, resp_cap, cmd.seq, NackCode::BAD_FORMAT,
                        "unhandled cmd");
  }
}

/* Core Loop — 50 Hz deterministic sense -> detect -> track/sequence -> adapt -> safety */
ActuatorOutput OneCoreBrain::tick(uint32_t now_ms,
                                  const SensorRaw& raw_sensors) {
  float dt_sec = CONTROL_DT_SEC;
  if (has_ticked_ && now_ms > last_tick_ms_) {
    dt_sec = static_cast<float>(now_ms - last_tick_ms_) * 0.001f;
    if (dt_sec > 0.25f) dt_sec = 0.25f;
  }
  last_tick_ms_ = now_ms;
  has_ticked_ = true;

  // 1) Sense & filter
  last_sensors_ = filter_.update(raw_sensors, now_ms);

  // 2) Detect learned intent continuously from filtered 4D features
  last_intent_ = learner_.classify(last_sensors_.features);

  // 3) Compute desired actuator command according to active mode
  ActuatorCommand desired;
  desired.pan_deg = safety_.lastOutput().pan_deg;
  desired.tilt_deg = safety_.lastOutput().tilt_deg;

  const SystemState st = safety_.state();
  if (st == SystemState::ACTIVE_DIRECT) {
    desired = direct_cmd_;
  } else if (st == SystemState::ACTIVE_TRACK) {
    desired = tracker_.computeControl(
        now_ms, dt_sec, safety_.lastOutput().pan_deg,
        safety_.lastOutput().tilt_deg, last_sensors_, learner_.params(),
        track_approach_enabled_);
    learner_.adaptTracking(tracker_.state().est_x, tracker_.state().est_y,
                           tracker_.state().vel_x, tracker_.state().vel_y,
                           tracker_.state().target_visible);
  } else if (st == SystemState::ACTIVE_SEQUENCE) {
    bool use_tracker = false;
    bool seq_approach = false;
    desired = sequencer_.tick(now_ms, safety_.lastOutput(), last_sensors_,
                              tracker_.state(), last_intent_, use_tracker,
                              seq_approach);
    if (use_tracker) {
      desired = tracker_.computeControl(
          now_ms, dt_sec, safety_.lastOutput().pan_deg,
          safety_.lastOutput().tilt_deg, last_sensors_, learner_.params(),
          seq_approach);
      learner_.adaptTracking(tracker_.state().est_x, tracker_.state().est_y,
                             tracker_.state().vel_x, tracker_.state().vel_y,
                             tracker_.state().target_visible);
    }
    if (!sequencer_.status().active) {
      // Sequence completed or timed out: return safely to ARMED (motors off).
      safety_.returnToArmed(now_ms);
    }
  } else {
    // IDLE_SAFE / ARMED / FAILSAFE: ensure sequence engine is stopped on failsafe.
    if (st == SystemState::FAILSAFE && sequencer_.status().active) {
      sequencer_.stop();
    }
  }

  // 4) Enforce watchdogs, battery failsafe, slew rate, bounds, and reversal interlock
  return safety_.enforceOutputs(now_ms, dt_sec, desired, last_sensors_);
}

TelemetrySnapshot OneCoreBrain::snapshot(uint32_t now_ms) const {
  TelemetrySnapshot t;
  t.uptime_ms = now_ms;
  t.state = safety_.state();
  t.fault = safety_.fault();
  std::snprintf(t.authority, sizeof(t.authority), "%s", safety_.authority());
  t.sensors = last_sensors_;
  t.actuators = safety_.lastOutput();
  t.tracker = tracker_.state();
  t.intent = last_intent_;
  t.adaptive = learner_.params();
  t.learned_class_count = learner_.activeClassCount();
  t.sequence = sequencer_.status();
  t.wd_cmd_remaining_ms = safety_.cmdWatchdogRemainingMs(now_ms);
  t.wd_link_remaining_ms = safety_.linkWatchdogRemainingMs(now_ms);
  return t;
}

}  // namespace onecore
