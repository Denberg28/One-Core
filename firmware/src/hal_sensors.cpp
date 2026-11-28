#include "hal_sensors.h"

#include <Arduino.h>
#include "one_core_config.h"

namespace onecore {

/* Hardware — ADC & ultrasonic timing bounds
   Echo pulse timeout is capped at 12000 us (~206 cm) so sensing never blocks the 20 ms loop. */
namespace {
constexpr uint32_t kUsEchoTimeoutUs = 12000;
constexpr float kAdcMaxMv = 3300.0f;
}  // namespace

void HalSensors::begin() {
  analogReadResolution(12);
  pinMode(PIN_US_TRIG, OUTPUT);
  pinMode(PIN_US_ECHO, INPUT);
  digitalWrite(PIN_US_TRIG, LOW);
}

SensorRaw HalSensors::sample() {
  SensorRaw raw;

  // 1) Ultrasonic distance measurement (bounded timeout <= 12 ms)
  digitalWrite(PIN_US_TRIG, LOW);
  delayMicroseconds(2);
  digitalWrite(PIN_US_TRIG, HIGH);
  delayMicroseconds(10);
  digitalWrite(PIN_US_TRIG, LOW);

  const unsigned long dur_us = pulseIn(PIN_US_ECHO, HIGH, kUsEchoTimeoutUs);
  if (dur_us > 100 && dur_us < kUsEchoTimeoutUs) {
    raw.distance_cm = static_cast<float>(dur_us) * 0.01715f;
    raw.distance_valid = true;
  } else {
    raw.distance_valid = false;
  }

  // 2) Normalized analog sensor inputs [0..1]
  raw.ir_left = static_cast<float>(analogReadMilliVolts(PIN_IR_LEFT_ADC)) / kAdcMaxMv;
  raw.ir_right = static_cast<float>(analogReadMilliVolts(PIN_IR_RIGHT_ADC)) / kAdcMaxMv;
  raw.aux = static_cast<float>(analogReadMilliVolts(PIN_AUX_SENSOR_ADC)) / kAdcMaxMv;

  // 3) Battery voltage via resistive divider
  const float batt_mv = static_cast<float>(analogReadMilliVolts(PIN_BATTERY_ADC));
  raw.battery_v = (batt_mv * 0.001f) * BATTERY_DIVIDER_RATIO;

  return raw;
}

}  // namespace onecore
