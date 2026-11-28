#pragma once

#include <cstdint>
#include "one_core_types.h"

/* ============================================================================
   Tracking — 2-Axis Alpha-Beta Target Tracker & PID Controller (target_tracker.h)
   Estimates target position and velocity, determines lock status, and computes
   servo pan/tilt and optional obstacle-safe TT motor approach/steering commands.
   ============================================================================ */

namespace onecore {

class TargetTracker {
 public:
  TargetTracker();

  void reset();
  void ingestObservation(const TargetObservation& obs, uint32_t now_ms);

  // Computes next servo & TT motor targets given current state, sensors, and adaptive params.
  ActuatorCommand computeControl(uint32_t now_ms, float dt_sec,
                                 float current_pan_deg, float current_tilt_deg,
                                 const SensorFiltered& sensors,
                                 const AdaptiveParams& adaptive,
                                 bool enable_tt_approach);

  const TrackerState& state() const { return state_; }

 private:
  static float clampf(float v, float lo, float hi);

  TrackerState state_;
  uint32_t last_obs_ms_ = 0;
  uint32_t lock_start_ms_ = 0;
  bool lock_timing_ = false;
  bool has_observation_ = false;
  float target_dist_cm_ = 100.0f;

  // Integrated servo setpoints for deadband-safe rate control
  bool setpoint_initialized_ = false;
  float pan_setpoint_deg_ = SERVO_PAN_NEUTRAL_DEG;
  float tilt_setpoint_deg_ = SERVO_TILT_NEUTRAL_DEG;
};

}  // namespace onecore
