#pragma once

#include <cstdint>

/* ============================================================================
   One-Core Authoritative Configuration (core/include/one_core_config.h)
   Single source of truth shared across ESP32-S3, Linux, Windows, and Android.
   Edit values here and update docs/CODE_EDIT_GUIDE.md when changed.
   ============================================================================ */

namespace onecore {

/* Version & Protocol — Identity
   Protocol v1 remains backward-compatible across 0.1.x and 0.2.x clients. */
constexpr uint8_t PROTO_VERSION = 1;
constexpr uint8_t CAPSULE_VERSION = 1;
constexpr const char* FW_VERSION = "0.2.0-rc.1";
constexpr uint16_t MAX_FRAME_LEN = 2048;        // Fits atomic Brain Capsule transfers safely
constexpr uint16_t MAX_CAPSULE_LEN = 1900;

/* Platform — Compile-time origin tag recorded in exported Brain Capsules */
#if defined(ONE_CORE_TARGET_ESP32S3) || defined(ESP32)
constexpr const char* PLATFORM_NAME = "esp32s3";
#elif defined(__ANDROID__)
constexpr const char* PLATFORM_NAME = "android";
#elif defined(_WIN32)
constexpr const char* PLATFORM_NAME = "windows";
#elif defined(__linux__)
constexpr const char* PLATFORM_NAME = "linux";
#else
constexpr const char* PLATFORM_NAME = "generic";
#endif

/* Network & Transport — Wi-Fi SoftAP and TCP/Serial settings */
constexpr const char* WIFI_AP_SSID = "OneCore-Brain";
constexpr const char* WIFI_AP_PASS = "onecore1234";
constexpr uint16_t TCP_CONTROL_PORT = 4210;
constexpr uint32_t SERIAL_BAUD_RATE = 115200;

/* Timing — Control loop and telemetry cadence */
constexpr uint32_t CONTROL_PERIOD_MS = 20;
constexpr float CONTROL_DT_SEC = 0.02f;
constexpr uint32_t TELEMETRY_PERIOD_MS = 100;

/* Safety — Watchdogs and authority timeouts
   Changing these requires re-running Gate D/E watchdog latency tests. */
constexpr uint32_t CMD_TIMEOUT_MS = 500;
constexpr uint32_t LINK_TIMEOUT_MS = 1500;
constexpr uint32_t HW_WDT_TIMEOUT_SEC = 3;

/* Safety — Battery monitoring (2S Li-ion / LiPo default) */
constexpr float BATTERY_DIVIDER_RATIO = 4.03f;
constexpr float BATTERY_NOMINAL_V = 7.4f;
constexpr float BATTERY_WARN_V = 6.8f;
constexpr float BATTERY_CRITICAL_V = 6.4f;
constexpr float BATTERY_RECOVER_V = 6.6f;
constexpr uint32_t BATTERY_FAULT_DEBOUNCE_MS = 500;
constexpr float BATTERY_MIN_VALID_V = 1.0f;

/* Hardware — ESP32-S3 GPIO pin assignments (avoid strapping pins 0, 3, 45, 46 for motors) */
constexpr int PIN_SERVO_PAN = 4;
constexpr int PIN_SERVO_TILT = 5;

constexpr int PIN_TT_LEFT_PWM = 6;
constexpr int PIN_TT_LEFT_IN1 = 7;
constexpr int PIN_TT_LEFT_IN2 = 15;

constexpr int PIN_TT_RIGHT_PWM = 16;
constexpr int PIN_TT_RIGHT_IN1 = 17;
constexpr int PIN_TT_RIGHT_IN2 = 18;

constexpr int PIN_BATTERY_ADC = 1;       // ADC1_CH0 (safe with Wi-Fi active)
constexpr int PIN_US_TRIG = 9;           // Ultrasonic HC-SR04 trigger
constexpr int PIN_US_ECHO = 10;          // Ultrasonic HC-SR04 echo (5V -> 3.3V divider)
constexpr int PIN_IR_LEFT_ADC = 2;       // ADC1_CH1 left proximity/line sensor
constexpr int PIN_IR_RIGHT_ADC = 3;      // ADC1_CH2 right proximity/line sensor
constexpr int PIN_AUX_SENSOR_ADC = 8;    // ADC1_CH7 auxiliary analog sensor
constexpr int PIN_STATUS_LED = 48;       // Onboard RGB/status LED on DevKitC-1

/* Actuators — Servo PWM & physical angle limits */
constexpr uint16_t SERVO_PWM_FREQ_HZ = 50;
constexpr uint16_t SERVO_PULSE_MIN_US = 500;
constexpr uint16_t SERVO_PULSE_MAX_US = 2500;
constexpr float SERVO_PAN_MIN_DEG = 15.0f;
constexpr float SERVO_PAN_MAX_DEG = 165.0f;
constexpr float SERVO_PAN_NEUTRAL_DEG = 90.0f;
constexpr float SERVO_TILT_MIN_DEG = 25.0f;
constexpr float SERVO_TILT_MAX_DEG = 155.0f;
constexpr float SERVO_TILT_NEUTRAL_DEG = 90.0f;
constexpr float SERVO_MAX_SLEW_DEG_PER_SEC = 180.0f;
constexpr float SERVO_DEADBAND_DEG = 0.5f;
constexpr bool FAILSAFE_SERVO_DETACH = true;

/* Actuators — TT DC Motor PWM & reversal interlock */
constexpr uint16_t TT_PWM_FREQ_HZ = 1000;
constexpr float TT_MAX_DUTY = 0.85f;
constexpr float TT_DEADBAND = 0.05f;
constexpr float TT_MAX_SLEW_PER_SEC = 3.0f;
constexpr uint32_t TT_REVERSAL_DEADTIME_MS = 120;

/* Tracking — Alpha-Beta filter & critically-damped rate control gains */
constexpr float TRACK_ALPHA = 0.45f;
constexpr float TRACK_BETA = 0.12f;
constexpr float TRACK_MIN_CONFIDENCE = 0.35f;
constexpr uint32_t TRACK_LOST_TIMEOUT_MS = 800;
constexpr float TRACK_LOCK_ERR = 0.04f;
constexpr uint32_t TRACK_LOCK_HOLD_MS = 120;

constexpr float TRACK_PAN_KP = 95.0f;
constexpr float TRACK_PAN_KD = 8.0f;
constexpr float TRACK_TILT_KP = 85.0f;
constexpr float TRACK_TILT_KD = 7.0f;

constexpr float TRACK_APPROACH_DIST_CM = 30.0f;
constexpr float TRACK_MIN_SAFE_DIST_CM = 15.0f;
constexpr float TRACK_DRIVE_KP = 0.015f;
constexpr float TRACK_STEER_KP = 0.45f;

/* Learning — Online Welford prototype learner, reinforcement & bounded NLMS */
constexpr uint8_t LEARN_MAX_CLASSES = 8;
constexpr uint8_t LEARN_FEATURE_DIM = 4;        // [dist_norm, ir_left, ir_right, aux]
constexpr float LEARN_EMA_ALPHA = 0.25f;
constexpr float LEARN_MIN_CONFIDENCE = 0.45f;
constexpr float LEARN_DEFAULT_VAR = 0.04f;      // Prior variance before >= 2 samples
constexpr float LEARN_MIN_VAR = 0.005f;         // Floor preventing division-by-zero overfit
constexpr float LEARN_MAX_VAR = 0.50f;

constexpr float ADAPT_TRIM_RATE = 0.03f;        // NLMS step size for quasi-static servo trim
constexpr float ADAPT_TRIM_MAX_DEG = 10.0f;     // Hard safety clamp (+/-10 deg)
constexpr float ADAPT_GAIN_MIN = 0.65f;         // Hard safety clamp on tracking gain scale
constexpr float ADAPT_GAIN_MAX = 1.35f;

/* Incubation — Deterministic growth stage promotion thresholds */
constexpr uint8_t INCUBATE_MIN_CLASSES = 2;
constexpr uint32_t INCUBATE_SPROUT_EXP = 4;
constexpr uint32_t INCUBATE_ADAPT_EXP = 16;
constexpr uint32_t INCUBATE_READY_EXP = 40;
constexpr float INCUBATE_MIN_ACCURACY = 0.80f;

/* Sequence Engine — Capacity and bounds */
constexpr uint8_t SEQ_MAX_STEPS = 16;
constexpr uint32_t SEQ_DEFAULT_STEP_TIMEOUT_MS = 5000;
constexpr uint32_t SEQ_MAX_STEP_TIMEOUT_MS = 60000;

}  // namespace onecore
