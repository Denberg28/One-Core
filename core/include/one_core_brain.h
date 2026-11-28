#pragma once

#include <cstddef>
#include <cstdint>
#include "adaptive_learner.h"
#include "capsule.h"
#include "one_core_types.h"
#include "protocol.h"
#include "safety_controller.h"
#include "sensor_filter.h"
#include "sequence_engine.h"
#include "target_tracker.h"

/* ============================================================================
   Core Orchestrator — Portable Growing OneCoreBrain (core/include/one_core_brain.h)
   Deterministic 50 Hz AI brain shared identically across ESP32-S3, Android,
   Windows, and Linux. Manages sensing, Welford intent learning, reinforcement,
   target tracking, sequential control, incubation growth metrics, safety
   enforcement, and cross-system Brain Capsule transfer.
   ============================================================================ */

namespace onecore {

class PersistenceBackend {
 public:
  virtual ~PersistenceBackend() = default;
  virtual bool save(const PersistedBrainState& state) = 0;
  virtual bool load(PersistedBrainState& out_state) = 0;
};

class OneCoreBrain {
 public:
  OneCoreBrain();

  void init(uint32_t now_ms, PersistenceBackend* storage = nullptr);

  size_t handleFrame(const char* frame, size_t len, uint32_t now_ms,
                     char* resp_buf, size_t resp_cap);

  ActuatorOutput tick(uint32_t now_ms, const SensorRaw& raw_sensors);

  TelemetrySnapshot snapshot(uint32_t now_ms) const;

  // Portable Brain Capsule export/import/merge (architecture-independent JSON + CRC16)
  size_t exportCapsule(char* out_buf, size_t out_cap) const;
  bool importCapsule(const char* capsule_str, size_t len, uint32_t now_ms);
  bool mergeCapsule(const char* capsule_str, size_t len, uint32_t now_ms);

  // Direct read-only accessors
  SystemState state() const { return safety_.state(); }
  FaultCode fault() const { return safety_.fault(); }
  const SensorFiltered& sensors() const { return last_sensors_; }
  const TrackerState& tracker() const { return tracker_.state(); }
  const IntentPrediction& intent() const { return last_intent_; }
  const AdaptiveParams& adaptive() const { return learner_.params(); }
  const SequenceStatus& sequenceStatus() const { return sequencer_.status(); }
  uint8_t learnedClassCount() const { return learner_.activeClassCount(); }
  GrowthMetrics growth() const;

 private:
  PersistedBrainState buildPersistedState() const;
  bool applyPersistedState(const PersistedBrainState& saved, bool increment_gen);
  bool persistCurrentState();

  SensorFilter filter_;
  TargetTracker tracker_;
  AdaptiveLearner learner_;
  SequenceEngine sequencer_;
  SafetyController safety_;
  PersistenceBackend* storage_ = nullptr;

  uint32_t last_tick_ms_ = 0;
  bool has_ticked_ = false;
  bool prev_tracker_locked_ = false;

  uint16_t generation_ = 1;
  char origin_platform_[16] = {0};
  uint32_t experience_samples_ = 0;
  uint32_t feedback_total_ = 0;
  uint32_t feedback_positive_ = 0;
  uint32_t tracking_locks_ = 0;

  SensorFiltered last_sensors_;
  IntentPrediction last_intent_;
  ActuatorCommand direct_cmd_;
  bool track_approach_enabled_ = false;
};

}  // namespace onecore
