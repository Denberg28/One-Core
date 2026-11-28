#pragma once

#include <cstdint>
#include "one_core_types.h"

/* ============================================================================
   Sequential Control — Deterministic Sequence Engine (sequence_engine.h)
   Executes ordered multi-step tasks combining servo moves, TT motor drive,
   target lock tracking, sensor predicates, and learned intent triggers.
   ============================================================================ */

namespace onecore {

class SequenceEngine {
 public:
  SequenceEngine();

  bool loadSteps(const SequenceStep* steps, uint8_t count);
  void clear();

  bool start(uint32_t now_ms);
  void stop();

  // Advances active step and produces actuator targets (plus whether tracker should drive).
  ActuatorCommand tick(uint32_t now_ms, const ActuatorOutput& current_out,
                       const SensorFiltered& sensors,
                       const TrackerState& tracker,
                       const IntentPrediction& intent,
                       bool& out_use_tracker, bool& out_track_approach);

  const SequenceStatus& status() const { return status_; }
  uint8_t stepCount() const { return count_; }
  const SequenceStep& step(uint8_t idx) const {
    return steps_[idx < SEQ_MAX_STEPS ? idx : 0];
  }

  void exportTo(PersistedBrainState& out) const;
  bool importFrom(const PersistedBrainState& in);

 private:
  void advanceStep(uint32_t now_ms);
  static float clampf(float v, float lo, float hi);

  SequenceStep steps_[SEQ_MAX_STEPS];
  uint8_t count_ = 0;
  SequenceStatus status_;
  uint32_t step_start_ms_ = 0;
};

}  // namespace onecore
