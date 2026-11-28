#include "sensor_filter.h"

#include <algorithm>
#include <cmath>

namespace onecore {

/* Sensing — Filter smoothing coefficients
   Edit EMA alpha values to trade latency against noise rejection (0.05..0.8). */
namespace {
constexpr float kDistEmaAlpha = 0.35f;
constexpr float kAnalogEmaAlpha = 0.30f;
constexpr float kBatteryEmaAlpha = 0.15f;
constexpr float kDistNormMaxCm = 200.0f;
constexpr float kBattCompMin = 0.85f;
constexpr float kBattCompMax = 1.20f;
}  // namespace

SensorFilter::SensorFilter() { reset(); }

void SensorFilter::reset() {
  dist_count_ = 0;
  dist_idx_ = 0;
  batt_count_ = 0;
  batt_idx_ = 0;
  initialized_ = false;
  low_batt_timing_ = false;
  low_batt_start_ms_ = 0;
  filtered_ = SensorFiltered{};
}

float SensorFilter::clampf(float v, float lo, float hi) {
  if (!std::isfinite(v)) return lo;
  if (v < lo) return lo;
  if (v > hi) return hi;
  return v;
}

float SensorFilter::pushMedian(float* ring, uint8_t& count, uint8_t& idx,
                               float value) {
  ring[idx] = value;
  idx = static_cast<uint8_t>((idx + 1) % kWindowSize);
  if (count < kWindowSize) {
    ++count;
  }

  float sorted[kWindowSize];
  for (uint8_t i = 0; i < count; ++i) {
    sorted[i] = ring[i];
  }
  for (uint8_t i = 1; i < count; ++i) {
    const float key = sorted[i];
    int j = static_cast<int>(i) - 1;
    while (j >= 0 && sorted[j] > key) {
      sorted[j + 1] = sorted[j];
      --j;
    }
    sorted[j + 1] = key;
  }
  return sorted[count / 2];
}

/* Sensing — Main filter update
   Applies median + EMA, builds normalized [0..1] ML feature vector, and
   computes debounced battery warning/critical flags + voltage sag compensation. */
SensorFiltered SensorFilter::update(const SensorRaw& raw, uint32_t now_ms) {
  const float raw_dist =
      raw.distance_valid ? clampf(raw.distance_cm, 2.0f, 400.0f)
                         : filtered_.distance_cm;
  const float med_dist = pushMedian(dist_ring_, dist_count_, dist_idx_, raw_dist);

  const float raw_batt = clampf(raw.battery_v, 0.0f, 20.0f);
  const float med_batt = pushMedian(batt_ring_, batt_count_, batt_idx_, raw_batt);

  const float ir_l = clampf(raw.ir_left, 0.0f, 1.0f);
  const float ir_r = clampf(raw.ir_right, 0.0f, 1.0f);
  const float aux = clampf(raw.aux, 0.0f, 1.0f);

  if (!initialized_) {
    filtered_.distance_cm = med_dist;
    filtered_.ir_left = ir_l;
    filtered_.ir_right = ir_r;
    filtered_.aux = aux;
    filtered_.battery_v = med_batt;
    initialized_ = true;
  } else {
    filtered_.distance_cm += kDistEmaAlpha * (med_dist - filtered_.distance_cm);
    filtered_.ir_left += kAnalogEmaAlpha * (ir_l - filtered_.ir_left);
    filtered_.ir_right += kAnalogEmaAlpha * (ir_r - filtered_.ir_right);
    filtered_.aux += kAnalogEmaAlpha * (aux - filtered_.aux);
    filtered_.battery_v += kBatteryEmaAlpha * (med_batt - filtered_.battery_v);
  }

  // Normalize sensor readings to [0..1] for on-device nearest-centroid learning.
  filtered_.features[0] = clampf(filtered_.distance_cm / kDistNormMaxCm, 0.0f, 1.0f);
  filtered_.features[1] = filtered_.ir_left;
  filtered_.features[2] = filtered_.ir_right;
  filtered_.features[3] = filtered_.aux;

  // Battery health & debounced critical cutoff (with recovery hysteresis).
  const bool battery_present = filtered_.battery_v >= BATTERY_MIN_VALID_V;
  if (!battery_present) {
    filtered_.battery_warn = false;
    filtered_.battery_critical = false;
    low_batt_timing_ = false;
    filtered_.battery_comp_scale = 1.0f;
  } else {
    filtered_.battery_warn = (filtered_.battery_v <= BATTERY_WARN_V);

    if (filtered_.battery_v <= BATTERY_CRITICAL_V) {
      if (!low_batt_timing_) {
        low_batt_timing_ = true;
        low_batt_start_ms_ = now_ms;
      } else if ((now_ms - low_batt_start_ms_) >= BATTERY_FAULT_DEBOUNCE_MS) {
        filtered_.battery_critical = true;
      }
    } else if (filtered_.battery_v >= BATTERY_RECOVER_V) {
      low_batt_timing_ = false;
      filtered_.battery_critical = false;
    }

    // Scale motor duty gently to preserve consistent torque as pack voltage sags.
    const float raw_comp = BATTERY_NOMINAL_V / filtered_.battery_v;
    filtered_.battery_comp_scale = clampf(raw_comp, kBattCompMin, kBattCompMax);
  }

  return filtered_;
}

}  // namespace onecore
