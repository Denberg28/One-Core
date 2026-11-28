#pragma once

#include <cstdint>
#include "one_core_types.h"

/* ============================================================================
   Sensing — Sensor Filter & Battery Monitor (sensor_filter.h)
   Rejects single-sample spikes via a 5-point median window, smooths with EMA,
   normalizes features for the intent classifier, and monitors battery health.
   ============================================================================ */

namespace onecore {

class SensorFilter {
 public:
  SensorFilter();

  void reset();
  SensorFiltered update(const SensorRaw& raw, uint32_t now_ms);
  const SensorFiltered& current() const { return filtered_; }

 private:
  static constexpr uint8_t kWindowSize = 5;

  float pushMedian(float* ring, uint8_t& count, uint8_t& idx, float value);
  static float clampf(float v, float lo, float hi);

  float dist_ring_[kWindowSize] = {200.0f, 200.0f, 200.0f, 200.0f, 200.0f};
  uint8_t dist_count_ = 0;
  uint8_t dist_idx_ = 0;

  float batt_ring_[kWindowSize] = {
      BATTERY_NOMINAL_V, BATTERY_NOMINAL_V, BATTERY_NOMINAL_V,
      BATTERY_NOMINAL_V, BATTERY_NOMINAL_V};
  uint8_t batt_count_ = 0;
  uint8_t batt_idx_ = 0;

  bool initialized_ = false;
  bool low_batt_timing_ = false;
  uint32_t low_batt_start_ms_ = 0;

  SensorFiltered filtered_;
};

}  // namespace onecore
