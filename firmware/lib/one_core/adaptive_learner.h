#pragma once

#include <cstdint>
#include "one_core_types.h"

/* ============================================================================
   Learning — Lightweight On-Device Adaptive Learner (adaptive_learner.h)
   1) Nearest-Centroid Online Intent Classifier (up to LEARN_MAX_CLASSES) with
      incremental EMA updates and associated user-taught servo/TT action hints.
   2) Bounded Normalized LMS (NLMS) servo trim & tracking gain adaptation that
      compensates mechanical bias/sag without violating hard safety clamps.
   ============================================================================ */

namespace onecore {

class AdaptiveLearner {
 public:
  AdaptiveLearner();

  void resetAll();
  void resetAdaptiveParams();

  // Teach or reinforce an intent class [0..LEARN_MAX_CLASSES-1] with a 4D feature vector.
  bool teachIntent(uint8_t class_id, const float features[LEARN_FEATURE_DIM],
                   float action_pan_deg, float action_tilt_deg,
                   float action_tt_speed);

  // Classify a normalized 4D sensor feature vector into the closest learned intent.
  IntentPrediction classify(const float features[LEARN_FEATURE_DIM]) const;

  // Bounded NLMS update called during active tracking to eliminate steady-state bias.
  void adaptTracking(float err_x, float err_y, float vel_x, float vel_y,
                     bool target_visible);

  uint8_t activeClassCount() const;
  const IntentPrototype& prototype(uint8_t class_id) const {
    return classes_[class_id < LEARN_MAX_CLASSES ? class_id : 0];
  }
  const AdaptiveParams& params() const { return params_; }

  // Export/import for local NVS/flash persistence with validation.
  void exportTo(PersistedBrainState& out) const;
  bool importFrom(const PersistedBrainState& in);

 private:
  static float clampf(float v, float lo, float hi);

  IntentPrototype classes_[LEARN_MAX_CLASSES];
  AdaptiveParams params_;
};

}  // namespace onecore
