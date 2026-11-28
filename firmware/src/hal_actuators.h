#pragma once

#include "one_core_types.h"

/* ============================================================================
   ESP32-S3 HAL — Servos & TT Motors (hal_actuators.h)
   Drives 2x 50 Hz LEDC servos and 2x 1 kHz H-bridge TT DC gear motors.
   Boots directly into safe COAST / detached state before enabling PWM.
   ============================================================================ */

namespace onecore {

class HalActuators {
 public:
  void begin();
  void apply(const ActuatorOutput& out);
  void forceSafeNow();
};

}  // namespace onecore
