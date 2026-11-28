#include "safety_controller.h"

#include <cmath>
#include <cstring>

namespace onecore {

SafetyController::SafetyController() {
  state_ = SystemState::BOOT;
  fault_ = FaultCode::NONE;
  forceSafeOutputs(false);
}

void SafetyController::init(uint32_t now_ms) {
  state_ = SystemState::IDLE_SAFE;
  fault_ = FaultCode::NONE;
  authority_[0] = '\0';
  last_seq_ = 0;
  has_seq_ = false;
  last_rx_ms_ = now_ms;
  last_cmd_ms_ = now_ms;
  left_motor_ = MotorChannelState{};
  right_motor_ = MotorChannelState{};
  forceSafeOutputs(false);
}

float SafetyController::clampf(float v, float lo, float hi) {
  if (!std::isfinite(v)) return 0.0f;
  if (v < lo) return lo;
  if (v > hi) return hi;
  return v;
}

float SafetyController::slewStep(float current, float target, float max_delta) {
  const float diff = target - current;
  if (diff > max_delta) return current + max_delta;
  if (diff < -max_delta) return current - max_delta;
  return target;
}

/* Safety — Authority claim & explicit takeover
   Prevents competing links. Explicit takeover immediately drops to IDLE_SAFE
   with safe outputs so the new controller must deliberately re-arm. */
NackCode SafetyController::claimAuthority(const char* src, uint32_t seq,
                                          uint32_t now_ms,
                                          bool force_takeover) {
  if (src == nullptr || src[0] == '\0') {
    return NackCode::BAD_FORMAT;
  }

  const bool same_src = hasAuthority() && (std::strncmp(authority_, src, sizeof(authority_)) == 0);

  if (hasAuthority() && !same_src && !force_takeover) {
    return NackCode::AUTHORITY_CONFLICT;
  }

  // If transferring authority or reconnecting a new session, NEVER stay armed/moving.
  if (!same_src || force_takeover) {
    if (state_ != SystemState::FAILSAFE) {
      state_ = SystemState::IDLE_SAFE;
      forceSafeOutputs(false);
    }
    std::strncpy(authority_, src, sizeof(authority_) - 1);
    authority_[sizeof(authority_) - 1] = '\0';
    last_seq_ = seq;
    has_seq_ = true;
  } else {
    // Re-hello from same client resets session safely without auto-arming.
    if (state_ != SystemState::FAILSAFE) {
      state_ = SystemState::IDLE_SAFE;
      forceSafeOutputs(false);
    }
    last_seq_ = seq;
    has_seq_ = true;
  }

  last_rx_ms_ = now_ms;
  last_cmd_ms_ = now_ms;
  return NackCode::OK;
}

/* Safety — Command source & freshness validation
   Rejects unauthorized clients and stale/duplicate sequence numbers.
   Only actual motion commands set refreshes_motion_cmd = true. */
NackCode SafetyController::validateAuthorized(const char* src, uint32_t seq,
                                              uint32_t now_ms,
                                              bool refreshes_motion_cmd) {
  if (src == nullptr || src[0] == '\0') {
    return NackCode::BAD_FORMAT;
  }
  if (!hasAuthority() || std::strncmp(authority_, src, sizeof(authority_)) != 0) {
    return NackCode::AUTHORITY_CONFLICT;
  }
  if (has_seq_ && seq <= last_seq_) {
    return NackCode::STALE_SEQ;
  }

  last_seq_ = seq;
  has_seq_ = true;
  last_rx_ms_ = now_ms;
  if (refreshes_motion_cmd) {
    last_cmd_ms_ = now_ms;
  }
  return NackCode::OK;
}

NackCode SafetyController::arm(uint32_t now_ms) {
  if (state_ == SystemState::FAILSAFE || fault_ != FaultCode::NONE) {
    return NackCode::FAULT_ACTIVE;
  }
  if (state_ != SystemState::IDLE_SAFE && state_ != SystemState::ARMED) {
    return NackCode::INVALID_STATE;
  }
  state_ = SystemState::ARMED;
  last_cmd_ms_ = now_ms;
  output_.servos_enabled = true;
  output_.motors_enabled = false;  // Motors energize only on active mode commands
  output_.tt_left = 0.0f;
  output_.tt_right = 0.0f;
  return NackCode::OK;
}

NackCode SafetyController::returnToArmed(uint32_t now_ms) {
  if (state_ == SystemState::FAILSAFE || fault_ != FaultCode::NONE) {
    return NackCode::FAULT_ACTIVE;
  }
  if (state_ == SystemState::BOOT || state_ == SystemState::IDLE_SAFE) {
    return NackCode::INVALID_STATE;
  }
  state_ = SystemState::ARMED;
  last_cmd_ms_ = now_ms;
  output_.servos_enabled = true;
  output_.motors_enabled = false;
  output_.tt_left = 0.0f;
  output_.tt_right = 0.0f;
  left_motor_.current_duty = 0.0f;
  right_motor_.current_duty = 0.0f;
  return NackCode::OK;
}

NackCode SafetyController::disarm(uint32_t now_ms) {
  (void)now_ms;
  if (state_ == SystemState::FAILSAFE) {
    return NackCode::FAULT_ACTIVE;
  }
  state_ = SystemState::IDLE_SAFE;
  forceSafeOutputs(false);
  return NackCode::OK;
}

/* Safety — Emergency Stop (universal override)
   Accepted from any source in any state; immediately enters FAILSAFE and cuts power. */
void SafetyController::triggerEstop(uint32_t now_ms) {
  enterFailsafe(FaultCode::ESTOP, now_ms);
}

/* Safety — Explicit failsafe recovery
   Requires underlying hardware/battery fault to clear; transitions to IDLE_SAFE, NEVER ARMED. */
NackCode SafetyController::clearFault(uint32_t now_ms,
                                      const SensorFiltered& sensors) {
  if (state_ != SystemState::FAILSAFE) {
    return NackCode::OK;
  }
  if (sensors.battery_critical) {
    return NackCode::FAULT_ACTIVE;
  }
  fault_ = FaultCode::NONE;
  state_ = SystemState::IDLE_SAFE;
  last_rx_ms_ = now_ms;
  last_cmd_ms_ = now_ms;
  forceSafeOutputs(false);
  return NackCode::OK;
}

NackCode SafetyController::setMode(ControlMode mode, uint32_t now_ms) {
  if (state_ == SystemState::FAILSAFE) {
    return NackCode::FAULT_ACTIVE;
  }
  if (state_ == SystemState::BOOT || state_ == SystemState::IDLE_SAFE) {
    return NackCode::INVALID_STATE;
  }

  switch (mode) {
    case ControlMode::DIRECT:
      state_ = SystemState::ACTIVE_DIRECT;
      break;
    case ControlMode::TRACK:
      state_ = SystemState::ACTIVE_TRACK;
      break;
    case ControlMode::SEQUENCE:
      state_ = SystemState::ACTIVE_SEQUENCE;
      break;
  }
  last_cmd_ms_ = now_ms;
  return NackCode::OK;
}

void SafetyController::enterFailsafe(FaultCode fault, uint32_t now_ms) {
  (void)now_ms;
  fault_ = fault;
  state_ = SystemState::FAILSAFE;
  forceSafeOutputs(true);
}

void SafetyController::forceSafeOutputs(bool is_failsafe) {
  output_.tt_left = 0.0f;
  output_.tt_right = 0.0f;
  output_.motors_enabled = false;
  left_motor_.current_duty = 0.0f;
  right_motor_.current_duty = 0.0f;
  left_motor_.last_dir = 0;
  right_motor_.last_dir = 0;

  if (is_failsafe && FAILSAFE_SERVO_DETACH) {
    output_.servos_enabled = false;
  } else {
    output_.pan_deg = SERVO_PAN_NEUTRAL_DEG;
    output_.tilt_deg = SERVO_TILT_NEUTRAL_DEG;
    output_.servos_enabled = false;
  }
}

/* Safety — TT Motor channel slew rate + reversal dead-time interlock
   Forces at least TT_REVERSAL_DEADTIME_MS at 0% coast before flipping polarity
   to protect H-bridge FETs and TT plastic gearboxes from reversal current spikes. */
float SafetyController::enforceMotorChannel(MotorChannelState& ch,
                                            float target_duty, float batt_comp,
                                            float dt_sec, uint32_t now_ms) {
  float scaled = target_duty * batt_comp;
  scaled = clampf(scaled, -TT_MAX_DUTY, TT_MAX_DUTY);
  if (std::fabs(scaled) < TT_DEADBAND) {
    scaled = 0.0f;
  }

  const int8_t desired_dir = (scaled > 0.0f) ? 1 : ((scaled < 0.0f) ? -1 : 0);

  // Reversal interlock check
  if (ch.last_dir != 0 && desired_dir != 0 && desired_dir != ch.last_dir) {
    if (std::fabs(ch.current_duty) > 0.001f) {
      // First ramp/drop to zero coast and start dead-time timer.
      ch.current_duty = 0.0f;
      ch.coast_start_ms = now_ms;
      return 0.0f;
    }
    if ((now_ms - ch.coast_start_ms) < TT_REVERSAL_DEADTIME_MS) {
      return 0.0f;
    }
    ch.last_dir = desired_dir;
  } else if (desired_dir == 0) {
    if (std::fabs(ch.current_duty) > 0.001f) {
      ch.coast_start_ms = now_ms;
    }
    ch.current_duty = 0.0f;
    if ((now_ms - ch.coast_start_ms) >= TT_REVERSAL_DEADTIME_MS) {
      ch.last_dir = 0;
    }
    return 0.0f;
  } else {
    ch.last_dir = desired_dir;
  }

  const float max_delta = TT_MAX_SLEW_PER_SEC * dt_sec;
  ch.current_duty = slewStep(ch.current_duty, scaled, max_delta);
  return ch.current_duty;
}

/* Safety — Periodic watchdog, battery cutoff, and physical output enforcement */
ActuatorOutput SafetyController::enforceOutputs(uint32_t now_ms, float dt_sec,
                                                const ActuatorCommand& desired,
                                                const SensorFiltered& sensors) {
  if (dt_sec < 0.001f) dt_sec = CONTROL_DT_SEC;

  // 1) Battery critical cutoff overrides any armed/active state.
  if (sensors.battery_critical && state_ != SystemState::FAILSAFE) {
    enterFailsafe(FaultCode::LOW_BATTERY, now_ms);
    return output_;
  }

  const bool is_energized = (state_ == SystemState::ARMED ||
                             state_ == SystemState::ACTIVE_DIRECT ||
                             state_ == SystemState::ACTIVE_TRACK ||
                             state_ == SystemState::ACTIVE_SEQUENCE);

  // 2) Link loss watchdog (applies whenever armed or active).
  if (is_energized && (now_ms - last_rx_ms_) > LINK_TIMEOUT_MS) {
    enterFailsafe(FaultCode::LINK_TIMEOUT, now_ms);
    return output_;
  }

  // 3) Direct motion freshness watchdog: ping alone never sustains stale direct motion!
  if (state_ == SystemState::ACTIVE_DIRECT &&
      (now_ms - last_cmd_ms_) > CMD_TIMEOUT_MS) {
    state_ = SystemState::ARMED;
    output_.tt_left = 0.0f;
    output_.tt_right = 0.0f;
    output_.motors_enabled = false;
    left_motor_.current_duty = 0.0f;
    right_motor_.current_duty = 0.0f;
    return output_;
  }

  // 4) Non-active states strictly enforce safe outputs.
  if (state_ == SystemState::BOOT || state_ == SystemState::IDLE_SAFE) {
    forceSafeOutputs(false);
    return output_;
  }
  if (state_ == SystemState::FAILSAFE) {
    forceSafeOutputs(true);
    return output_;
  }
  if (state_ == SystemState::ARMED) {
    output_.servos_enabled = true;
    output_.motors_enabled = false;
    output_.tt_left = 0.0f;
    output_.tt_right = 0.0f;
    left_motor_.current_duty = 0.0f;
    right_motor_.current_duty = 0.0f;
    return output_;
  }

  // 5) Active modes: enforce servo bounds, deadband, and slew rate.
  const float target_pan =
      clampf(desired.pan_deg, SERVO_PAN_MIN_DEG, SERVO_PAN_MAX_DEG);
  const float target_tilt =
      clampf(desired.tilt_deg, SERVO_TILT_MIN_DEG, SERVO_TILT_MAX_DEG);
  const float max_servo_step = SERVO_MAX_SLEW_DEG_PER_SEC * dt_sec;

  if (std::fabs(target_pan - output_.pan_deg) >= SERVO_DEADBAND_DEG) {
    output_.pan_deg = slewStep(output_.pan_deg, target_pan, max_servo_step);
  }
  if (std::fabs(target_tilt - output_.tilt_deg) >= SERVO_DEADBAND_DEG) {
    output_.tilt_deg = slewStep(output_.tilt_deg, target_tilt, max_servo_step);
  }
  output_.servos_enabled = true;

  // 6) Active TT motor outputs with battery compensation & reversal interlock.
  output_.tt_left = enforceMotorChannel(
      left_motor_, desired.tt_left, sensors.battery_comp_scale, dt_sec, now_ms);
  output_.tt_right = enforceMotorChannel(
      right_motor_, desired.tt_right, sensors.battery_comp_scale, dt_sec, now_ms);
  output_.motors_enabled =
      (std::fabs(output_.tt_left) > 0.0f || std::fabs(output_.tt_right) > 0.0f);

  return output_;
}

uint32_t SafetyController::cmdWatchdogRemainingMs(uint32_t now_ms) const {
  if (state_ != SystemState::ACTIVE_DIRECT) return CMD_TIMEOUT_MS;
  const uint32_t elapsed = now_ms - last_cmd_ms_;
  return (elapsed >= CMD_TIMEOUT_MS) ? 0 : (CMD_TIMEOUT_MS - elapsed);
}

uint32_t SafetyController::linkWatchdogRemainingMs(uint32_t now_ms) const {
  if (!hasAuthority()) return 0;
  const uint32_t elapsed = now_ms - last_rx_ms_;
  return (elapsed >= LINK_TIMEOUT_MS) ? 0 : (LINK_TIMEOUT_MS - elapsed);
}

}  // namespace onecore
