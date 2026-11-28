#include "hal_actuators.h"

#include <Arduino.h>
#include <cmath>
#include "one_core_config.h"

namespace onecore {

/* Hardware — ESP32-S3 LEDC channels and resolutions
   Servos use 14-bit PWM at 50 Hz (~1.22 us/tick precision).
   TT motors use 10-bit PWM at 1 kHz (0..1023 duty steps). */
namespace {
constexpr uint8_t kChServoPan = 0;
constexpr uint8_t kChServoTilt = 1;
constexpr uint8_t kChTtLeft = 2;
constexpr uint8_t kChTtRight = 3;

constexpr uint8_t kServoResBits = 14;
constexpr uint32_t kServoMaxDuty = (1u << kServoResBits) - 1u;
constexpr uint32_t kServoPeriodUs = 1000000u / SERVO_PWM_FREQ_HZ;

constexpr uint8_t kTtResBits = 10;
constexpr uint32_t kTtMaxDuty = (1u << kTtResBits) - 1u;

uint32_t angleToServoDuty(float deg) {
  if (deg < 0.0f) deg = 0.0f;
  if (deg > 180.0f) deg = 180.0f;
  const float us =
      static_cast<float>(SERVO_PULSE_MIN_US) +
      (deg / 180.0f) *
          static_cast<float>(SERVO_PULSE_MAX_US - SERVO_PULSE_MIN_US);
  return static_cast<uint32_t>((us / static_cast<float>(kServoPeriodUs)) *
                               static_cast<float>(kServoMaxDuty));
}

void writeTtChannel(uint8_t ledc_ch, int pin_in1, int pin_in2, float duty,
                    bool enabled) {
  if (!enabled || std::fabs(duty) < 0.001f) {
    // Safe COAST output: both direction inputs LOW, PWM 0.
    digitalWrite(pin_in1, LOW);
    digitalWrite(pin_in2, LOW);
    ledcWrite(ledc_ch, 0);
    return;
  }

  if (duty > 0.0f) {
    digitalWrite(pin_in1, HIGH);
    digitalWrite(pin_in2, LOW);
  } else {
    digitalWrite(pin_in1, LOW);
    digitalWrite(pin_in2, HIGH);
  }

  float mag = std::fabs(duty);
  if (mag > TT_MAX_DUTY) mag = TT_MAX_DUTY;
  ledcWrite(ledc_ch, static_cast<uint32_t>(mag * static_cast<float>(kTtMaxDuty)));
}
}  // namespace

void HalActuators::begin() {
  // Set motor direction pins LOW before attaching LEDC to prevent boot twitch.
  pinMode(PIN_TT_LEFT_IN1, OUTPUT);
  pinMode(PIN_TT_LEFT_IN2, OUTPUT);
  pinMode(PIN_TT_RIGHT_IN1, OUTPUT);
  pinMode(PIN_TT_RIGHT_IN2, OUTPUT);
  digitalWrite(PIN_TT_LEFT_IN1, LOW);
  digitalWrite(PIN_TT_LEFT_IN2, LOW);
  digitalWrite(PIN_TT_RIGHT_IN1, LOW);
  digitalWrite(PIN_TT_RIGHT_IN2, LOW);

  ledcSetup(kChServoPan, SERVO_PWM_FREQ_HZ, kServoResBits);
  ledcAttachPin(PIN_SERVO_PAN, kChServoPan);

  ledcSetup(kChServoTilt, SERVO_PWM_FREQ_HZ, kServoResBits);
  ledcAttachPin(PIN_SERVO_TILT, kChServoTilt);

  ledcSetup(kChTtLeft, TT_PWM_FREQ_HZ, kTtResBits);
  ledcAttachPin(PIN_TT_LEFT_PWM, kChTtLeft);

  ledcSetup(kChTtRight, TT_PWM_FREQ_HZ, kTtResBits);
  ledcAttachPin(PIN_TT_RIGHT_PWM, kChTtRight);

  forceSafeNow();
}

void HalActuators::apply(const ActuatorOutput& out) {
  if (out.servos_enabled) {
    ledcWrite(kChServoPan, angleToServoDuty(out.pan_deg));
    ledcWrite(kChServoTilt, angleToServoDuty(out.tilt_deg));
  } else {
    ledcWrite(kChServoPan, 0);
    ledcWrite(kChServoTilt, 0);
  }

  writeTtChannel(kChTtLeft, PIN_TT_LEFT_IN1, PIN_TT_LEFT_IN2, out.tt_left,
                 out.motors_enabled);
  writeTtChannel(kChTtRight, PIN_TT_RIGHT_IN1, PIN_TT_RIGHT_IN2, out.tt_right,
                 out.motors_enabled);
}

void HalActuators::forceSafeNow() {
  ActuatorOutput safe;
  safe.servos_enabled = false;
  safe.motors_enabled = false;
  safe.tt_left = 0.0f;
  safe.tt_right = 0.0f;
  apply(safe);
}

}  // namespace onecore
