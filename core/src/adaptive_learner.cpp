#include "adaptive_learner.h"

#include <cmath>

namespace onecore {

/* Learning — Variance-weighted similarity scale and NLMS regularization
   kMahalanobisScale controls how confidence decays with normalized distance. */
namespace {
constexpr float kMahalanobisScale = 0.55f;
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

/* Learning — Online Welford mean + variance prototype training
   Tracks both per-sensor centroid and variance so sensors that are consistent
   for a given intent dominate classification while noisy channels are downweighted. */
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
    p.reward_count = 0;
    p.correction_count = 0;
    for (uint8_t d = 0; d < LEARN_FEATURE_DIM; ++d) {
      p.centroid[d] = clampf(features[d], 0.0f, 1.0f);
      p.variance[d] = LEARN_DEFAULT_VAR;
    }
    p.action_pan_deg = pan;
    p.action_tilt_deg = tilt;
    p.action_tt_speed = speed;
  } else {
    const float inv_n = 1.0f / static_cast<float>(p.sample_count + 1);
    const float alpha = (inv_n > LEARN_EMA_ALPHA) ? inv_n : LEARN_EMA_ALPHA;
    for (uint8_t d = 0; d < LEARN_FEATURE_DIM; ++d) {
      const float f = clampf(features[d], 0.0f, 1.0f);
      const float delta = f - p.centroid[d];
      p.centroid[d] += alpha * delta;
      const float delta2 = f - p.centroid[d];
      // Exponentially-weighted Welford variance update (O(1) RAM, handles gradual drift)
      const float next_var = (1.0f - alpha) * p.variance[d] + alpha * (delta * delta2);
      p.variance[d] = clampf(next_var, LEARN_MIN_VAR, LEARN_MAX_VAR);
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

/* Learning — Reinforcement feedback (+1 confirm / -1 correction)
   Positive feedback sharpens variance slightly; negative feedback widens variance
   conservatively so overconfident false positives are suppressed. */
bool AdaptiveLearner::reinforce(uint8_t class_id, bool positive) {
  if (class_id >= LEARN_MAX_CLASSES || !classes_[class_id].active) {
    return false;
  }
  IntentPrototype& p = classes_[class_id];
  if (positive) {
    if (p.reward_count < 65000) ++p.reward_count;
  } else {
    if (p.correction_count < 65000) ++p.correction_count;
    for (uint8_t d = 0; d < LEARN_FEATURE_DIM; ++d) {
      p.variance[d] = clampf(p.variance[d] * 1.15f, LEARN_MIN_VAR, LEARN_MAX_VAR);
    }
  }
  return true;
}

/* Learning — Drift-tracking reinforcement with live sensor vector
   When a user confirms a prediction under shifted lighting/environment conditions,
   gently adapts the class centroid (alpha=0.18) while preserving variance bounds. */
bool AdaptiveLearner::reinforceWithFeatures(
    uint8_t class_id, const float features[LEARN_FEATURE_DIM], bool positive) {
  if (!reinforce(class_id, positive)) return false;
  if (!positive || features == nullptr) return true;

  IntentPrototype& p = classes_[class_id];
  constexpr float kDriftAlpha = 0.18f;
  for (uint8_t d = 0; d < LEARN_FEATURE_DIM; ++d) {
    const float f = clampf(features[d], 0.0f, 1.0f);
    const float delta = f - p.centroid[d];
    p.centroid[d] = clampf(p.centroid[d] + kDriftAlpha * delta, 0.0f, 1.0f);
    const float delta2 = f - p.centroid[d];
    const float next_var =
        (1.0f - kDriftAlpha) * p.variance[d] + kDriftAlpha * (delta * delta2);
    p.variance[d] = clampf(next_var, LEARN_MIN_VAR, LEARN_MAX_VAR);
  }
  return true;
}

/* Portability — Sample-weighted merge of a remote Brain Capsule into local knowledge
   Non-overlapping classes are adopted directly; overlapping classes combine centroids
   and pooled variances weighted by sample_count, while keeping all bounds strictly clamped. */
bool AdaptiveLearner::mergeFrom(const PersistedBrainState& remote) {
  if (remote.magic != 0x4F4E4543 || remote.schema_version != 2) {
    return false;
  }

  for (uint8_t i = 0; i < LEARN_MAX_CLASSES; ++i) {
    const IntentPrototype& r = remote.classes[i];
    if (!r.active) continue;

    IntentPrototype& l = classes_[i];
    if (!l.active) {
      l = r;
      for (uint8_t d = 0; d < LEARN_FEATURE_DIM; ++d) {
        l.centroid[d] = clampf(l.centroid[d], 0.0f, 1.0f);
        l.variance[d] = clampf(l.variance[d], LEARN_MIN_VAR, LEARN_MAX_VAR);
      }
      l.action_pan_deg = clampf(l.action_pan_deg, SERVO_PAN_MIN_DEG, SERVO_PAN_MAX_DEG);
      l.action_tilt_deg = clampf(l.action_tilt_deg, SERVO_TILT_MIN_DEG, SERVO_TILT_MAX_DEG);
      l.action_tt_speed = clampf(l.action_tt_speed, -TT_MAX_DUTY, TT_MAX_DUTY);
    } else {
      const float wl = static_cast<float>(l.sample_count > 0 ? l.sample_count : 1);
      const float wr = static_cast<float>(r.sample_count > 0 ? r.sample_count : 1);
      const float wsum = wl + wr;
      for (uint8_t d = 0; d < LEARN_FEATURE_DIM; ++d) {
        const float rc = clampf(r.centroid[d], 0.0f, 1.0f);
        const float rv = clampf(r.variance[d], LEARN_MIN_VAR, LEARN_MAX_VAR);
        const float merged_c = (wl * l.centroid[d] + wr * rc) / wsum;
        const float dl = l.centroid[d] - merged_c;
        const float dr = rc - merged_c;
        const float pooled_v =
            (wl * (l.variance[d] + dl * dl) + wr * (rv + dr * dr)) / wsum;
        l.centroid[d] = clampf(merged_c, 0.0f, 1.0f);
        l.variance[d] = clampf(pooled_v, LEARN_MIN_VAR, LEARN_MAX_VAR);
      }
      l.action_pan_deg = clampf(
          (wl * l.action_pan_deg + wr * r.action_pan_deg) / wsum,
          SERVO_PAN_MIN_DEG, SERVO_PAN_MAX_DEG);
      l.action_tilt_deg = clampf(
          (wl * l.action_tilt_deg + wr * r.action_tilt_deg) / wsum,
          SERVO_TILT_MIN_DEG, SERVO_TILT_MAX_DEG);
      l.action_tt_speed = clampf(
          (wl * l.action_tt_speed + wr * r.action_tt_speed) / wsum,
          -TT_MAX_DUTY, TT_MAX_DUTY);
      const uint32_t tot_s = static_cast<uint32_t>(l.sample_count) + r.sample_count;
      const uint32_t tot_r = static_cast<uint32_t>(l.reward_count) + r.reward_count;
      const uint32_t tot_c = static_cast<uint32_t>(l.correction_count) + r.correction_count;
      l.sample_count = static_cast<uint16_t>(tot_s > 65000 ? 65000 : tot_s);
      l.reward_count = static_cast<uint16_t>(tot_r > 65000 ? 65000 : tot_r);
      l.correction_count = static_cast<uint16_t>(tot_c > 65000 ? 65000 : tot_c);
    }
  }

  // Blend adaptive control params weighted by update experience within strict safety bounds.
  if (remote.adaptive.updates > 0) {
    const float wl = static_cast<float>(params_.updates);
    const float wr = static_cast<float>(remote.adaptive.updates);
    const float wsum = wl + wr;
    if (wsum > 0.0f) {
      params_.pan_trim_deg = clampf(
          (wl * params_.pan_trim_deg + wr * remote.adaptive.pan_trim_deg) / wsum,
          -ADAPT_TRIM_MAX_DEG, ADAPT_TRIM_MAX_DEG);
      params_.tilt_trim_deg = clampf(
          (wl * params_.tilt_trim_deg + wr * remote.adaptive.tilt_trim_deg) / wsum,
          -ADAPT_TRIM_MAX_DEG, ADAPT_TRIM_MAX_DEG);
      params_.gain_scale = clampf(
          (wl * params_.gain_scale + wr * remote.adaptive.gain_scale) / wsum,
          ADAPT_GAIN_MIN, ADAPT_GAIN_MAX);
      params_.updates += remote.adaptive.updates;
    }
  }
  return true;
}

/* Learning — Diagonal Mahalanobis nearest-prototype classification
   Computes sqrt(sum((x_d - mu_d)^2 / (var_d + floor))) so low-variance sensors
   drive high-precision recognition across noisy environments. */
IntentPrediction AdaptiveLearner::classify(
    const float features[LEARN_FEATURE_DIM]) const {
  IntentPrediction best;
  float best_dist = 999.0f;
  int8_t best_id = -1;

  for (uint8_t i = 0; i < LEARN_MAX_CLASSES; ++i) {
    if (!classes_[i].active) continue;
    float sum_norm_sq = 0.0f;
    for (uint8_t d = 0; d < LEARN_FEATURE_DIM; ++d) {
      const float diff = clampf(features[d], 0.0f, 1.0f) - classes_[i].centroid[d];
      const float var = clampf(classes_[i].variance[d], LEARN_MIN_VAR, LEARN_MAX_VAR);
      sum_norm_sq += (diff * diff) / (var + 0.02f);
    }
    const float dist = std::sqrt(sum_norm_sq / static_cast<float>(LEARN_FEATURE_DIM));
    if (dist < best_dist) {
      best_dist = dist;
      best_id = static_cast<int8_t>(i);
    }
  }

  if (best_id < 0) {
    return best;
  }

  const float conf = std::exp(-kMahalanobisScale * best_dist);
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
   Updates steady-state trim only during quasi-static near-target tracking so
   large transient slews never corrupt mechanical trim calibration. */
void AdaptiveLearner::adaptTracking(float err_x, float err_y, float vel_x,
                                    float vel_y, bool target_visible) {
  if (!target_visible) return;
  if (!std::isfinite(err_x) || !std::isfinite(err_y)) return;

  const float speed_mag = std::fabs(vel_x) + std::fabs(vel_y);
  const float err_mag = std::fabs(err_x) + std::fabs(err_y);

  if (err_mag < 0.15f && speed_mag < 0.25f) {
    const float norm = kNlmsEpsilon + err_x * err_x + err_y * err_y;
    const float step_x = ADAPT_TRIM_RATE * (err_x / norm);
    const float step_y = ADAPT_TRIM_RATE * (err_y / norm);

    params_.pan_trim_deg = clampf(params_.pan_trim_deg + step_x,
                                  -ADAPT_TRIM_MAX_DEG, ADAPT_TRIM_MAX_DEG);
    params_.tilt_trim_deg = clampf(params_.tilt_trim_deg + step_y,
                                   -ADAPT_TRIM_MAX_DEG, ADAPT_TRIM_MAX_DEG);
  }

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

bool AdaptiveLearner::safetyBoundsOk() const {
  return std::isfinite(params_.pan_trim_deg) &&
         std::isfinite(params_.tilt_trim_deg) &&
         std::isfinite(params_.gain_scale) &&
         std::fabs(params_.pan_trim_deg) <= ADAPT_TRIM_MAX_DEG + 1e-4f &&
         std::fabs(params_.tilt_trim_deg) <= ADAPT_TRIM_MAX_DEG + 1e-4f &&
         params_.gain_scale >= ADAPT_GAIN_MIN - 1e-4f &&
         params_.gain_scale <= ADAPT_GAIN_MAX + 1e-4f;
}

void AdaptiveLearner::exportTo(PersistedBrainState& out) const {
  for (uint8_t i = 0; i < LEARN_MAX_CLASSES; ++i) {
    out.classes[i] = classes_[i];
  }
  out.adaptive = params_;
}

bool AdaptiveLearner::importFrom(const PersistedBrainState& in) {
  if (in.magic != 0x4F4E4543 || in.schema_version != 2) {
    return false;
  }
  for (uint8_t i = 0; i < LEARN_MAX_CLASSES; ++i) {
    IntentPrototype p = in.classes[i];
    if (p.active) {
      for (uint8_t d = 0; d < LEARN_FEATURE_DIM; ++d) {
        p.centroid[d] = clampf(p.centroid[d], 0.0f, 1.0f);
        p.variance[d] = clampf(p.variance[d], LEARN_MIN_VAR, LEARN_MAX_VAR);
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
