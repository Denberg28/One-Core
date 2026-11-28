#pragma once

#include "one_core_types.h"

/* ============================================================================
   ESP32-S3 HAL — Sensors & Battery ADC (hal_sensors.h)
   Reads HC-SR04 ultrasonic range, dual IR proximity ADC, aux analog sensor,
   and 2S Li-ion battery voltage divider using bounded non-blocking timeouts.
   ============================================================================ */

namespace onecore {

class HalSensors {
 public:
  void begin();
  SensorRaw sample();
};

}  // namespace onecore
