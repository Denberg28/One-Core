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
  prev_tracker_locked_ = false;
  generation_ = 1;
  std::snprintf(origin_platform_, sizeof(origin_platform_), "%s", PLATFORM_NAME);
  experience_samples_ = 0;
  feedback_total_ = 0;
  feedback_positive_ = 0;
  tracking_locks_ = 0;
  direct_cmd_ = ActuatorCommand{};
  track_approach_enabled_ = false;

  if (storage_ != nullptr) {
    PersistedBrainState saved;
    if (storage_->load(saved) && saved.magic == 0x4F4E4543 &&
        saved.schema_version == 2 && saved.crc16 == computeStateCrc(saved)) {
      applyPersistedState(saved, false);
    }
  }
}

PersistedBrainState OneCoreBrain::buildPersistedState() const {
  PersistedBrainState state;
  state.magic = 0x4F4E4543;
  state.schema_version = 2;
  state.generation = generation_;
  std::snprintf(state.origin_platform, sizeof(state.origin_platform), "%s",
                origin_platform_[0] != '\0' ? origin_platform_ : PLATFORM_NAME);
  state.experience_samples = experience_samples_;
  state.feedback_total = feedback_total_;
  state.feedback_positive = feedback_positive_;
  state.tracking_locks = tracking_locks_;
  learner_.exportTo(state);
  sequencer_.exportTo(state);
  state.crc16 = computeStateCrc(state);
  return state;
}

bool OneCoreBrain::applyPersistedState(const PersistedBrainState& saved,
                                       bool increment_gen) {
  if (!learner_.importFrom(saved)) return false;
  if (!sequencer_.importFrom(saved)) return false;

  generation_ = saved.generation > 0 ? saved.generation : 1;
  if (increment_gen && generation_ < 65000) {
    ++generation_;
  }
  if (saved.origin_platform[0] != '\0') {
    std::snprintf(origin_platform_, sizeof(origin_platform_), "%s",
                  saved.origin_platform);
  }
  experience_samples_ = saved.experience_samples;
  feedback_total_ = saved.feedback_total;
  feedback_positive_ = saved.feedback_positive;
  tracking_locks_ = saved.tracking_locks;
  return true;
}

bool OneCoreBrain::persistCurrentState() {
  if (storage_ == nullptr) return false;
  const PersistedBrainState state = buildPersistedState();
  return storage_->save(state);
}

/* Portability — Export architecture-independent Brain Capsule (JSON + CRC16) */
size_t OneCoreBrain::exportCapsule(char* out_buf, size_t out_cap) const {
  const PersistedBrainState state = buildPersistedState();
  return encodeBrainCapsule(state, out_buf, out_cap);
}

/* Portability — Import Brain Capsule safely without ever auto-arming
   Corrupt or malformed capsules leave live brain state untouched. */
bool OneCoreBrain::importCapsule(const char* capsule_str, size_t len,
                                 uint32_t now_ms) {
  PersistedBrainState parsed;
  if (!decodeBrainCapsule(capsule_str, len, parsed)) {
    return false;
  }
  // Safety invariant: importing a transferred brain always stops active motion first.
  sequencer_.stop();
  tracker_.reset();
  if (safety_.state() != SystemState::FAILSAFE &&
      safety_.state() != SystemState::IDLE_SAFE) {
    safety_.disarm(now_ms);
  }
  if (!applyPersistedState(parsed, true)) {
    return false;
  }
  // Record current host as latest origin in lineage after successful transfer.
  std::snprintf(origin_platform_, sizeof(origin_platform_), "%s", PLATFORM_NAME);
  (void)persistCurrentState();
  return true;
}

/* Portability — Distributed Brain Capsule Merge
   Combines learned classes & adaptive params from another platform/device without
   wiping local skills. Enforces safe IDLE_SAFE state and increments generation. */
bool OneCoreBrain::mergeCapsule(const char* capsule_str, size_t len,
                                uint32_t now_ms) {
  PersistedBrainState parsed;
  if (!decodeBrainCapsule(capsule_str, len, parsed)) {
    return false;
  }
  sequencer_.stop();
  tracker_.reset();
  if (safety_.state() != SystemState::FAILSAFE &&
      safety_.state() != SystemState::IDLE_SAFE) {
    safety_.disarm(now_ms);
  }
  if (!learner_.mergeFrom(parsed)) {
    return false;
  }
  // Adopt remote sequence only if local node has none loaded.
  if (sequencer_.stepCount() == 0 && parsed.sequence_count > 0) {
    (void)sequencer_.importFrom(parsed);
  }
  const uint16_t max_gen =
      (parsed.generation > generation_) ? parsed.generation : generation_;
  generation_ = (max_gen < 65000) ? static_cast<uint16_t>(max_gen + 1) : 65000;
  experience_samples_ += parsed.experience_samples;
  feedback_total_ += parsed.feedback_total;
  feedback_positive_ += parsed.feedback_positive;
  tracking_locks_ += parsed.tracking_locks;
  std::snprintf(origin_platform_, sizeof(origin_platform_), "%s", PLATFORM_NAME);
  (void)persistCurrentState();
  return true;
}

/* Incubation — Evaluate measurable growth maturity stage */
GrowthMetrics OneCoreBrain::growth() const {
  GrowthMetrics g;
  g.generation = generation_;
  std::snprintf(g.origin_platform, sizeof(g.origin_platform), "%s",
                origin_platform_[0] != '\0' ? origin_platform_ : PLATFORM_NAME);
  g.experience_samples = experience_samples_;
  g.feedback_total = feedback_total_;
  g.feedback_positive = feedback_positive_;
  g.intent_accuracy =
      (feedback_total_ > 0)
          ? (static_cast<float>(feedback_positive_) /
             static_cast<float>(feedback_total_))
          : 0.0f;
  g.tracking_locks = tracking_locks_;
  g.active_classes = learner_.activeClassCount();
  g.safety_bounds_ok = learner_.safetyBoundsOk();

  if (g.safety_bounds_ok && g.active_classes >= INCUBATE_MIN_CLASSES &&
      g.experience_samples >= INCUBATE_READY_EXP &&
      g.intent_accuracy >= INCUBATE_MIN_ACCURACY && g.tracking_locks >= 1) {
    g.stage = IncubationStage::INCUBATED;
  } else if (g.active_classes >= INCUBATE_MIN_CLASSES &&
             g.experience_samples >= INCUBATE_ADAPT_EXP) {
    g.stage = IncubationStage::ADAPTING;
  } else if (g.active_classes >= 1 &&
             g.experience_samples >= INCUBATE_SPROUT_EXP) {
    g.stage = IncubationStage::SPROUTING;
  } else {
    g.stage = IncubationStage::SEED;
  }
  return g;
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

  if (cmd.type == CommandType::STATUS) {
    const TelemetrySnapshot snap = snapshot(now_ms);
    return formatTelemetry(resp_buf, resp_cap, snap);
  }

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
        prev_tracker_locked_ = false;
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
      ++experience_samples_;
      return formatAck(resp_buf, resp_cap, cmd.seq, "learn_sample",
                       safety_.state());
    }

    case CommandType::LEARN_FEEDBACK: {
      const bool ok =
          has_ticked_
              ? learner_.reinforceWithFeatures(
                    cmd.learn_class, last_sensors_.features, cmd.feedback_positive)
              : learner_.reinforce(cmd.learn_class, cmd.feedback_positive);
      if (!ok) {
        return formatNack(resp_buf, resp_cap, cmd.seq, NackCode::OUT_OF_RANGE,
                          "class not active");
      }
      ++experience_samples_;
      ++feedback_total_;
      if (cmd.feedback_positive) ++feedback_positive_;
      return formatAck(resp_buf, resp_cap, cmd.seq, "learn_feedback",
                       safety_.state());
    }

    case CommandType::LEARN_RESET: {
      if (cmd.learn_reset_all) {
        learner_.resetAll();
        experience_samples_ = 0;
        feedback_total_ = 0;
        feedback_positive_ = 0;
        tracking_locks_ = 0;
        generation_ = 1;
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

    case CommandType::EXPORT_CAPSULE: {
      const size_t n = exportCapsule(resp_buf, resp_cap);
      if (n == 0) {
        return formatNack(resp_buf, resp_cap, cmd.seq,
                          NackCode::CAPACITY_EXCEEDED, "capsule overflow");
      }
      return n;
    }

    case CommandType::IMPORT_CAPSULE: {
      if (!importCapsule(frame, len, now_ms)) {
        return formatNack(resp_buf, resp_cap, cmd.seq, NackCode::BAD_FORMAT,
                          "invalid capsule");
      }
      char detail[32];
      std::snprintf(detail, sizeof(detail), "gen=%u",
                    static_cast<unsigned>(generation_));
      return formatAck(resp_buf, resp_cap, cmd.seq, "import_capsule",
                       safety_.state(), detail);
    }

    case CommandType::MERGE_CAPSULE: {
      if (!mergeCapsule(frame, len, now_ms)) {
        return formatNack(resp_buf, resp_cap, cmd.seq, NackCode::BAD_FORMAT,
                          "invalid capsule merge");
      }
      char detail[32];
      std::snprintf(detail, sizeof(detail), "gen=%u",
                    static_cast<unsigned>(generation_));
      return formatAck(resp_buf, resp_cap, cmd.seq, "merge_capsule",
                       safety_.state(), detail);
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

  last_sensors_ = filter_.update(raw_sensors, now_ms);
  last_intent_ = learner_.classify(last_sensors_.features);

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
    if (tracker_.state().locked && !prev_tracker_locked_) {
      ++tracking_locks_;
      ++experience_samples_;
    }
    prev_tracker_locked_ = tracker_.state().locked;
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
      if (tracker_.state().locked && !prev_tracker_locked_) {
        ++tracking_locks_;
        ++experience_samples_;
      }
      prev_tracker_locked_ = tracker_.state().locked;
    }
    if (!sequencer_.status().active) {
      safety_.returnToArmed(now_ms);
    }
  } else {
    prev_tracker_locked_ = false;
    if (st == SystemState::FAILSAFE && sequencer_.status().active) {
      sequencer_.stop();
    }
  }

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
  t.growth = growth();
  t.sequence = sequencer_.status();
  t.wd_cmd_remaining_ms = safety_.cmdWatchdogRemainingMs(now_ms);
  t.wd_link_remaining_ms = safety_.linkWatchdogRemainingMs(now_ms);
  return t;
}

}  // namespace onecore
