#pragma once

#include <cstddef>
#include <cstdint>
#include "adaptive_learner.h"
#include "one_core_types.h"
#include "protocol.h"
#include "safety_controller.h"
#include "sensor_filter.h"
#include "sequence_engine.h"
#include "target_tracker.h"

/* ============================================================================
   Core Orchestrator — OneCoreBrain (one_core_brain.h)
   Deterministic 50 Hz brain integrating sensing, intent detection, tracking,
   online adaptation, sequential task execution, safety enforcement, and
   local persistence callbacks.
   ============================================================================ */

namespace onecore {

// Local storage interface implemented by ESP32 NVS or host memory/file store.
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

  // Processes one incoming protocol frame and writes ACK/NACK/TELEM response into resp_buf.
  size_t handleFrame(const char* frame, size_t len, uint32_t now_ms,
                     char* resp_buf, size_t resp_cap);

  // Deterministic 50 Hz brain tick returning safety-enforced hardware outputs.
  ActuatorOutput tick(uint32_t now_ms, const SensorRaw& raw_sensors);

  // Builds a complete telemetry snapshot for 10 Hz broadcast or status query.
  TelemetrySnapshot snapshot(uint32_t now_ms) const;

  // Direct read-only accessors for diagnostics and unit tests.
  SystemState state() const { return safety_.state(); }
  FaultCode fault() const { return safety_.fault(); }
  const SensorFiltered& sensors() const { return last_sensors_; }
  const TrackerState& tracker() const { return tracker_.state(); }
  const IntentPrediction& intent() const { return last_intent_; }
  const AdaptiveParams& adaptive() const { return learner_.params(); }
  const SequenceStatus& sequenceStatus() const { return sequencer_.status(); }
  uint8_t learnedClassCount() const { return learner_.activeClassCount(); }

 private:
  bool persistCurrentState();

  SensorFilter filter_;
  TargetTracker tracker_;
  AdaptiveLearner learner_;
  SequenceEngine sequencer_;
  SafetyController safety_;
  PersistenceBackend* storage_ = nullptr;

  uint32_t last_tick_ms_ = 0;
  bool has_ticked_ = false;
  SensorFiltered last_sensors_;
  IntentPrediction last_intent_;
  ActuatorCommand direct_cmd_;
  bool track_approach_enabled_ = false;
};

}  // namespace onecore
