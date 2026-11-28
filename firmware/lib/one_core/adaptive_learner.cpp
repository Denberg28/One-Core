#include "adaptive_learner.h"

#include <cmath>

namespace onecore {

/* Learning — Similarity scale and NLMS regularization
   kSimilarityScale controls how steeply confidence decays with Euclidean feature distance. */
namespace {
constexpr float kSimilarityScale = 2.2f;
constexpr float kNlmsEpsilon = 0.05f;
constexpr float kGainAdaptRate = 0.004f;
}  // namespace

AdaptiveLearner::AdaptiveLearner() { resetAll(); }

void AdaptiveLearner::resetAll() {
  for (uint8_t i = 0; i < LEARN_MAX_CLASSES; ++i) {
    classes_[i] = IntentPrototype{};
  }
  resetAdaptiveParams();
}

void AdaptiveLearner::resetAdaptiveParams() { params_ = AdaptiveParams{}; }

float AdaptiveLearner::clampf(float v, float lo, float hi) {
  if (!std::isfinite(v)) return lo;
  if (v < lo) return lo;
  if (v > hi) return hi;
  return v;
}

/* Learning — Online incremental prototype training
   First sample seeds the class centroid; subsequent samples blend using EMA
   so the brain adapts smoothly to gradual sensor/environment drift. */
bool AdaptiveLearner::teachIntent(uint8_t class_id,
                                  const float features[LEARN_FEATURE_DIM],
                                  float action_pan_deg, float action_tilt_deg,
                                  float action_tt_speed) {
  if (class_id >= LEARN_MAX_CLASSES) return false;

  IntentPrototype& p = classes_[class_id];
  const float pan = clampf(action_pan_deg, SERVO_PAN_MIN_DEG, SERVO_PAN_MAX_DEG);
  const float tilt =
      clampf(action_tilt_deg, SERVO_TILT_MIN_DEG, SERVO_TILT_MAX_DEG);
  const float speed = clampf(action_tt_speed, -TT_MAX_DUTY, TT_MAX_DUTY);

  if (!p.active || p.sample_count == 0) {
    p.active = true;
    p.sample_count = 1;
    for (uint8_t d = 0; d < LEARN_FEATURE_DIM; ++d) {
      p.centroid[d] = clampf(features[d], 0.0f, 1.0f);
    }
    p.action_pan_deg = pan;
    p.action_tilt_deg = tilt;
    p.action_tt_speed = speed;
  } else {
    // Use 1/N early for fast convergence, then floor at LEARN_EMA_ALPHA for continuous adaptation.
    const float inv_n = 1.0f / static_cast<float>(p.sample_count + 1);
    const float alpha = (inv_n > LEARN_EMA_ALPHA) ? inv_n : LEARN_EMA_ALPHA;
    for (uint8_t d = 0; d < LEARN_FEATURE_DIM; ++d) {
      const float f = clampf(features[d], 0.0f, 1.0f);
      p.centroid[d] += alpha * (f - p.centroid[d]);
    }
    p.action_pan_deg += alpha * (pan - p.action_pan_deg);
    p.action_tilt_deg += alpha * (tilt - p.action_tilt_deg);
    p.action_tt_speed += alpha * (speed - p.action_tt_speed);
    if (p.sample_count < 65000) {
      ++p.sample_count;
    }
  }
  return true;
}

/* Learning — Nearest-Centroid classification
   Computes Euclidean distance in normalized 4D sensor space and maps to [0..1]
   confidence via exp(-kSimilarityScale * dist). Rejects matches below LEARN_MIN_CONFIDENCE. */
IntentPrediction AdaptiveLearner::classify(
    const float features[LEARN_FEATURE_DIM]) const {
  IntentPrediction best;
  float best_dist = 999.0f;
  int8_t best_id = -1;

  for (uint8_t i = 0; i < LEARN_MAX_CLASSES; ++i) {
    if (!classes_[i].active) continue;
    float sum_sq = 0.0f;
    for (uint8_t d = 0; d < LEARN_FEATURE_DIM; ++d) {
      const float diff = clampf(features[d], 0.0f, 1.0f) - classes_[i].centroid[d];
      sum_sq += diff * diff;
    }
    const float dist = std::sqrt(sum_sq);
    if (dist < best_dist) {
      best_dist = dist;
      best_id = static_cast<int8_t>(i);
    }
  }

  if (best_id < 0) {
    return best;
  }

  const float conf = std::exp(-kSimilarityScale * best_dist);
  best.distance = best_dist;
  best.confidence = clampf(conf, 0.0f, 1.0f);

  if (best.confidence >= LEARN_MIN_CONFIDENCE) {
    best.class_id = best_id;
    best.suggested_pan_deg = classes_[best_id].action_pan_deg;
    best.suggested_tilt_deg = classes_[best_id].action_tilt_deg;
    best.suggested_tt_speed = classes_[best_id].action_tt_speed;
  }
  return best;
}

/* Learning — Bounded NLMS servo trim & gain adaptation
   Adapts pan/tilt trim when small persistent errors occur near quasi-static targets,
   and damps gain_scale if oscillation is detected (error opposing velocity). */
void AdaptiveLearner::adaptTracking(float err_x, float err_y, float vel_x,
                                    float vel_y, bool target_visible) {
  if (!target_visible) return;
  if (!std::isfinite(err_x) || !std::isfinite(err_y)) return;

  const float speed_mag = std::fabs(vel_x) + std::fabs(vel_y);
  const float err_mag = std::fabs(err_x) + std::fabs(err_y);

  // Only adapt steady-state trim when near target and quasi-static (ignore large slews).
  if (err_mag < 0.15f && speed_mag < 0.25f) {
    const float norm = kNlmsEpsilon + err_x * err_x + err_y * err_y;
    const float step_x = ADAPT_TRIM_RATE * (err_x / norm);
    const float step_y = ADAPT_TRIM_RATE * (err_y / norm);

    params_.pan_trim_deg = clampf(params_.pan_trim_deg + step_x,
                                  -ADAPT_TRIM_MAX_DEG, ADAPT_TRIM_MAX_DEG);
    params_.tilt_trim_deg = clampf(params_.tilt_trim_deg + step_y,
                                   -ADAPT_TRIM_MAX_DEG, ADAPT_TRIM_MAX_DEG);
  }

  // If error and velocity frequently have opposite signs (overshoot/ringing), gently reduce gain;
  // if steady sluggish error persists with low velocity, gently increase gain within bounds.
  const float align = (err_x * vel_x) + (err_y * vel_y);

  if (align < -0.02f && speed_mag > 0.15f) {
    params_.gain_scale =
        clampf(params_.gain_scale - kGainAdaptRate, ADAPT_GAIN_MIN, ADAPT_GAIN_MAX);
  } else if (err_mag > 0.20f && speed_mag < 0.05f) {
    params_.gain_scale =
        clampf(params_.gain_scale + kGainAdaptRate, ADAPT_GAIN_MIN, ADAPT_GAIN_MAX);
  }

  ++params_.updates;
}

uint8_t AdaptiveLearner::activeClassCount() const {
  uint8_t count = 0;
  for (uint8_t i = 0; i < LEARN_MAX_CLASSES; ++i) {
    if (classes_[i].active) ++count;
  }
  return count;
}

void AdaptiveLearner::exportTo(PersistedBrainState& out) const {
  for (uint8_t i = 0; i < LEARN_MAX_CLASSES; ++i) {
    out.classes[i] = classes_[i];
  }
  out.adaptive = params_;
}

bool AdaptiveLearner::importFrom(const PersistedBrainState& in) {
  if (in.magic != 0x4F4E4543 || in.schema_version != 1) {
    return false;
  }
  for (uint8_t i = 0; i < LEARN_MAX_CLASSES; ++i) {
    IntentPrototype p = in.classes[i];
    if (p.active) {
      for (uint8_t d = 0; d < LEARN_FEATURE_DIM; ++d) {
        p.centroid[d] = clampf(p.centroid[d], 0.0f, 1.0f);
      }
      p.action_pan_deg =
          clampf(p.action_pan_deg, SERVO_PAN_MIN_DEG, SERVO_PAN_MAX_DEG);
      p.action_tilt_deg =
          clampf(p.action_tilt_deg, SERVO_TILT_MIN_DEG, SERVO_TILT_MAX_DEG);
      p.action_tt_speed = clampf(p.action_tt_speed, -TT_MAX_DUTY, TT_MAX_DUTY);
    }
    classes_[i] = p;
  }
  params_.pan_trim_deg =
      clampf(in.adaptive.pan_trim_deg, -ADAPT_TRIM_MAX_DEG, ADAPT_TRIM_MAX_DEG);
  params_.tilt_trim_deg =
      clampf(in.adaptive.tilt_trim_deg, -ADAPT_TRIM_MAX_DEG, ADAPT_TRIM_MAX_DEG);
  params_.gain_scale =
      clampf(in.adaptive.gain_scale, ADAPT_GAIN_MIN, ADAPT_GAIN_MAX);
  params_.updates = in.adaptive.updates;
  return true;
}

}  // namespace onecore
