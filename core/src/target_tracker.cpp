#include "target_tracker.h"

#include <cmath>

namespace onecore {

TargetTracker::TargetTracker() { reset(); }

void TargetTracker::reset() {
  state_ = TrackerState{};
  last_obs_ms_ = 0;
  lock_start_ms_ = 0;
  lock_timing_ = false;
  has_observation_ = false;
  target_dist_cm_ = 100.0f;
  setpoint_initialized_ = false;
  pan_setpoint_deg_ = SERVO_PAN_NEUTRAL_DEG;
  tilt_setpoint_deg_ = SERVO_TILT_NEUTRAL_DEG;
}

float TargetTracker::clampf(float v, float lo, float hi) {
  if (!std::isfinite(v)) return 0.0f;
  if (v < lo) return lo;
  if (v > hi) return hi;
  return v;
}

/* Tracking — Alpha-Beta measurement update
   Fuses new target error measurements with predicted motion to suppress jitter
   while remaining responsive to moving targets. */
void TargetTracker::ingestObservation(const TargetObservation& obs,
                                      uint32_t now_ms) {
  if (!obs.valid || obs.confidence < TRACK_MIN_CONFIDENCE) {
    return;
  }

  const float meas_x = clampf(obs.err_x, -1.0f, 1.0f);
  const float meas_y = clampf(obs.err_y, -1.0f, 1.0f);
  const float conf = clampf(obs.confidence, 0.0f, 1.0f);

  if (!has_observation_ || (now_ms - last_obs_ms_) > TRACK_LOST_TIMEOUT_MS) {
    state_.est_x = meas_x;
    state_.est_y = meas_y;
    state_.vel_x = 0.0f;
    state_.vel_y = 0.0f;
  } else {
    float dt = static_cast<float>(now_ms - last_obs_ms_) * 0.001f;
    if (dt < 0.005f) dt = CONTROL_DT_SEC;
    if (dt > 0.5f) dt = 0.5f;

    const float pred_x = state_.est_x + state_.vel_x * dt;
    const float pred_y = state_.est_y + state_.vel_y * dt;

    const float res_x = meas_x - pred_x;
    const float res_y = meas_y - pred_y;

    state_.est_x = clampf(pred_x + TRACK_ALPHA * res_x, -1.0f, 1.0f);
    state_.est_y = clampf(pred_y + TRACK_ALPHA * res_y, -1.0f, 1.0f);
    state_.vel_x = clampf(state_.vel_x + (TRACK_BETA / dt) * res_x, -5.0f, 5.0f);
    state_.vel_y = clampf(state_.vel_y + (TRACK_BETA / dt) * res_y, -5.0f, 5.0f);
  }

  state_.confidence = conf;
  state_.target_visible = true;
  target_dist_cm_ = clampf(obs.distance_cm, 2.0f, 400.0f);
  last_obs_ms_ = now_ms;
  has_observation_ = true;
}

/* Tracking — Closed-loop PD rate control & obstacle-safe TT approach
   When target is lost beyond TRACK_LOST_TIMEOUT_MS, holds current servo pose
   and stops TT motors immediately rather than chasing stale estimates. */
ActuatorCommand TargetTracker::computeControl(uint32_t now_ms, float dt_sec,
                                              float current_pan_deg,
                                              float current_tilt_deg,
                                              const SensorFiltered& sensors,
                                              const AdaptiveParams& adaptive,
                                              bool enable_tt_approach) {
  ActuatorCommand cmd;
  cmd.pan_deg = current_pan_deg;
  cmd.tilt_deg = current_tilt_deg;
  cmd.tt_left = 0.0f;
  cmd.tt_right = 0.0f;

  if (!has_observation_ || (now_ms - last_obs_ms_) > TRACK_LOST_TIMEOUT_MS) {
    state_.target_visible = false;
    state_.locked = false;
    state_.lock_duration_ms = 0;
    state_.confidence = 0.0f;
    lock_timing_ = false;
    setpoint_initialized_ = false;
    return cmd;
  }

  if (!setpoint_initialized_) {
    pan_setpoint_deg_ = current_pan_deg;
    tilt_setpoint_deg_ = current_tilt_deg;
    setpoint_initialized_ = true;
  }

  if (dt_sec < 0.001f) dt_sec = CONTROL_DT_SEC;

  // Lock band evaluation: both axes must remain inside TRACK_LOCK_ERR for TRACK_LOCK_HOLD_MS.
  const bool in_band = (std::fabs(state_.est_x) <= TRACK_LOCK_ERR) &&
                       (std::fabs(state_.est_y) <= TRACK_LOCK_ERR);
  if (in_band) {
    if (!lock_timing_) {
      lock_timing_ = true;
      lock_start_ms_ = now_ms;
      state_.lock_duration_ms = 0;
    } else {
      state_.lock_duration_ms = now_ms - lock_start_ms_;
      state_.locked = (state_.lock_duration_ms >= TRACK_LOCK_HOLD_MS);
    }
  } else {
    lock_timing_ = false;
    state_.locked = false;
    state_.lock_duration_ms = 0;
  }

  // Critically-damped rate control on integrated servo setpoints.
  const float g = clampf(adaptive.gain_scale, ADAPT_GAIN_MIN, ADAPT_GAIN_MAX);

  const float pan_rate_deg_s =
      g * (TRACK_PAN_KP * state_.est_x + TRACK_PAN_KD * state_.vel_x);
  const float tilt_rate_deg_s =
      g * (TRACK_TILT_KP * state_.est_y + TRACK_TILT_KD * state_.vel_y);

  pan_setpoint_deg_ = clampf(pan_setpoint_deg_ + pan_rate_deg_s * dt_sec,
                             SERVO_PAN_MIN_DEG, SERVO_PAN_MAX_DEG);
  tilt_setpoint_deg_ = clampf(tilt_setpoint_deg_ + tilt_rate_deg_s * dt_sec,
                              SERVO_TILT_MIN_DEG, SERVO_TILT_MAX_DEG);

  cmd.pan_deg = clampf(pan_setpoint_deg_ + adaptive.pan_trim_deg,
                       SERVO_PAN_MIN_DEG, SERVO_PAN_MAX_DEG);
  cmd.tilt_deg = clampf(tilt_setpoint_deg_ + adaptive.tilt_trim_deg,
                        SERVO_TILT_MIN_DEG, SERVO_TILT_MAX_DEG);

  // Optional TT motor differential approach with hard minimum-distance obstacle stop.
  if (enable_tt_approach) {
    const float effective_dist =
        (sensors.distance_cm < target_dist_cm_) ? sensors.distance_cm : target_dist_cm_;
    float fwd = 0.0f;
    if (effective_dist > TRACK_MIN_SAFE_DIST_CM) {
      const float dist_err = effective_dist - TRACK_APPROACH_DIST_CM;
      fwd = clampf(dist_err * TRACK_DRIVE_KP, -0.45f, 0.55f);
    } else {
      // Never drive forward inside safe obstacle clearance zone.
      fwd = 0.0f;
    }
    const float steer = clampf(state_.est_x * TRACK_STEER_KP, -0.50f, 0.50f);
    cmd.tt_left = clampf(fwd + steer, -TT_MAX_DUTY, TT_MAX_DUTY);
    cmd.tt_right = clampf(fwd - steer, -TT_MAX_DUTY, TT_MAX_DUTY);
  }

  return cmd;
}

}  // namespace onecore
