#pragma once

#include <cstdint>
#include "one_core_types.h"

/* ============================================================================
   Safety & Control Authority — State Machine & Output Envelope (safety_controller.h)
   Owns SystemState transitions, single active authority, monotonic seq checks,
   command/link watchdogs, battery failsafe, servo slew/bounds, and TT motor
   reversal dead-time interlock.
   ============================================================================ */

namespace onecore {

class SafetyController {
 public:
  SafetyController();

  void init(uint32_t now_ms);

  // Authority & sequence validation
  NackCode claimAuthority(const char* src, uint32_t seq, uint32_t now_ms,
                          bool force_takeover);
  NackCode validateAuthorized(const char* src, uint32_t seq, uint32_t now_ms,
                              bool refreshes_motion_cmd);

  // Explicit state transitions
  NackCode arm(uint32_t now_ms);
  NackCode returnToArmed(uint32_t now_ms);
  NackCode disarm(uint32_t now_ms);
  void triggerEstop(uint32_t now_ms);
  NackCode clearFault(uint32_t now_ms, const SensorFiltered& sensors);
  NackCode setMode(ControlMode mode, uint32_t now_ms);

  // Periodic watchdog + battery + output envelope enforcement (50 Hz)
  ActuatorOutput enforceOutputs(uint32_t now_ms, float dt_sec,
                                const ActuatorCommand& desired,
                                const SensorFiltered& sensors);

  SystemState state() const { return state_; }
  FaultCode fault() const { return fault_; }
  const char* authority() const { return authority_; }
  bool hasAuthority() const { return authority_[0] != '\0'; }
  const ActuatorOutput& lastOutput() const { return output_; }
  uint32_t cmdWatchdogRemainingMs(uint32_t now_ms) const;
  uint32_t linkWatchdogRemainingMs(uint32_t now_ms) const;

 private:
  struct MotorChannelState {
    float current_duty = 0.0f;
    int8_t last_dir = 0;  // -1 reverse, 0 coast, +1 forward
    uint32_t coast_start_ms = 0;
  };

  void enterFailsafe(FaultCode fault, uint32_t now_ms);
  void forceSafeOutputs(bool is_failsafe);
  float enforceMotorChannel(MotorChannelState& ch, float target_duty,
                            float batt_comp, float dt_sec, uint32_t now_ms);
  static float clampf(float v, float lo, float hi);
  static float slewStep(float current, float target, float max_delta);

  SystemState state_ = SystemState::BOOT;
  FaultCode fault_ = FaultCode::NONE;

  char authority_[24] = {0};
  uint32_t last_seq_ = 0;
  bool has_seq_ = false;
  uint32_t last_rx_ms_ = 0;
  uint32_t last_cmd_ms_ = 0;

  ActuatorOutput output_;
  MotorChannelState left_motor_;
  MotorChannelState right_motor_;
};

}  // namespace onecore
