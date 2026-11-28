#pragma once

#include <cstdint>
#include "one_core_types.h"

/* ============================================================================
   Learning — Growing On-Device Adaptive Learner (core/include/adaptive_learner.h)
   1) Online Welford Prototype Classifier: learns both per-feature mean
      (centroid) and diagonal variance per intent class so informative sensors
      carry higher weight than noisy channels.
   2) Reinforcement Feedback (`reinforce`): updates per-class maturity and
      rolling verified accuracy.
   3) Bounded NLMS servo trim & tracking gain adaptation strictly clamped to
      hardware safety limits.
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

  // User/host reinforcement feedback (+1 confirm, -1 correction) on a predicted class.
  bool reinforce(uint8_t class_id, bool positive);

  // Online drift-tracking reinforcement: nudges confirmed centroid gently toward live sensors.
  bool reinforceWithFeatures(uint8_t class_id,
                             const float features[LEARN_FEATURE_DIM],
                             bool positive);

  // Distributed growth: merges learned prototypes & bounded trims from another system's capsule.
  bool mergeFrom(const PersistedBrainState& remote);

  // Variance-weighted Mahalanobis-like classification in 4D normalized sensor space.
  IntentPrediction classify(const float features[LEARN_FEATURE_DIM]) const;

  // Bounded NLMS update called during active tracking to eliminate steady-state bias.
  void adaptTracking(float err_x, float err_y, float vel_x, float vel_y,
                     bool target_visible);

  uint8_t activeClassCount() const;
  const IntentPrototype& prototype(uint8_t class_id) const {
    return classes_[class_id < LEARN_MAX_CLASSES ? class_id : 0];
  }
  const AdaptiveParams& params() const { return params_; }
  bool safetyBoundsOk() const;

  void exportTo(PersistedBrainState& out) const;
  bool importFrom(const PersistedBrainState& in);

 private:
  static float clampf(float v, float lo, float hi);

  IntentPrototype classes_[LEARN_MAX_CLASSES];
  AdaptiveParams params_;
};

}  // namespace onecore
