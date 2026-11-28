#pragma once

#include <cstdint>

/* ============================================================================
   One-Core Authoritative Configuration (firmware/include/one_core_config.h)
   Single source of truth for hardware pins, actuator limits, watchdogs,
   battery thresholds, tracking gains, and online learning bounds.
   Edit values here and update docs/CODE_EDIT_GUIDE.md when changed.
   ============================================================================ */

namespace onecore {

/* Version & Protocol — Identity
   Protocol version must match Android ProtocolModels.PROTO_VERSION. */
constexpr uint8_t PROTO_VERSION = 1;
constexpr const char* FW_VERSION = "0.1.0-rc.1";
constexpr uint16_t MAX_FRAME_LEN = 512;

/* Network & Transport — Wi-Fi SoftAP and TCP/Serial settings
   Change AP SSID/password or TCP port here. Re-verify Android default host/port. */
constexpr const char* WIFI_AP_SSID = "OneCore-Brain";
constexpr const char* WIFI_AP_PASS = "onecore1234";
constexpr uint16_t TCP_CONTROL_PORT = 4210;
constexpr uint32_t SERIAL_BAUD_RATE = 115200;

/* Timing — Control loop and telemetry cadence
   Control loop runs at 50 Hz (20 ms); telemetry emits at 10 Hz (100 ms). */
constexpr uint32_t CONTROL_PERIOD_MS = 20;
constexpr float CONTROL_DT_SEC = 0.02f;
constexpr uint32_t TELEMETRY_PERIOD_MS = 100;

/* Safety — Watchdogs and authority timeouts
   CMD_TIMEOUT_MS drops active direct motion to IDLE_SAFE when commands stop.
   LINK_TIMEOUT_MS triggers FAILSAFE if no valid packet arrives on the active link.
   Changing these requires re-running Gate D/E watchdog latency tests. */
constexpr uint32_t CMD_TIMEOUT_MS = 500;
constexpr uint32_t LINK_TIMEOUT_MS = 1500;
constexpr uint32_t HW_WDT_TIMEOUT_SEC = 3;

/* Safety — Battery monitoring (2S Li-ion / LiPo default)
   Divider ratio = (R_top + R_bottom) / R_bottom; default 100k / 33k => ~4.03.
   CRITICAL cutoff requires sustained debounce to avoid false trips on motor surge. */
constexpr float BATTERY_DIVIDER_RATIO = 4.03f;
constexpr float BATTERY_NOMINAL_V = 7.4f;
constexpr float BATTERY_WARN_V = 6.8f;
constexpr float BATTERY_CRITICAL_V = 6.4f;
constexpr float BATTERY_RECOVER_V = 6.6f;
constexpr uint32_t BATTERY_FAULT_DEBOUNCE_MS = 500;
constexpr float BATTERY_MIN_VALID_V = 1.0f;  // Below 1V treated as USB-only bench power if bypassed

/* Hardware — ESP32-S3 GPIO pin assignments
   Verify board strapping pins before reassigning (avoid GPIO 0, 3, 45, 46 for motors). */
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
constexpr int PIN_US_ECHO = 10;          // Ultrasonic HC-SR04 echo (use 5V->3.3V divider)
constexpr int PIN_IR_LEFT_ADC = 2;       // ADC1_CH1 left proximity/line sensor
constexpr int PIN_IR_RIGHT_ADC = 3;      // ADC1_CH2 right proximity/line sensor
constexpr int PIN_AUX_SENSOR_ADC = 8;    // ADC1_CH7 auxiliary analog sensor
constexpr int PIN_STATUS_LED = 48;       // Onboard RGB/status LED on DevKitC-1

/* Actuators — Servo PWM & physical angle limits
   Standard 50 Hz servo pulse width (500–2500 us). Slew rate caps angular speed (deg/s). */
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

/* Actuators — TT DC Motor PWM & reversal interlock
   PWM frequency 1 kHz avoids audible whine on TT gear motors while keeping L298N/TB6612 cool.
   TT_REVERSAL_DEADTIME_MS enforces zero-output coast before reversing H-bridge direction. */
constexpr uint16_t TT_PWM_FREQ_HZ = 1000;
constexpr float TT_MAX_DUTY = 0.85f;            // Hard cap (85%) for thermal/current margin
constexpr float TT_DEADBAND = 0.05f;            // Commands below 5% map to 0 (coast)
constexpr float TT_MAX_SLEW_PER_SEC = 3.0f;     // Duty units/sec ramp limit
constexpr uint32_t TT_REVERSAL_DEADTIME_MS = 120;

/* Tracking — Alpha-Beta filter & closed-loop PID gains
   Target error inputs are normalized [-1.0, +1.0]. Lock requires error within TRACK_LOCK_ERR
   for TRACK_LOCK_HOLD_MS while target confidence >= TRACK_MIN_CONFIDENCE. */
constexpr float TRACK_ALPHA = 0.45f;
constexpr float TRACK_BETA = 0.12f;
constexpr float TRACK_MIN_CONFIDENCE = 0.35f;
constexpr uint32_t TRACK_LOST_TIMEOUT_MS = 800;
constexpr float TRACK_LOCK_ERR = 0.04f;         // ~2.0 deg equivalent lock band
constexpr uint32_t TRACK_LOCK_HOLD_MS = 120;

constexpr float TRACK_PAN_KP = 95.0f;           // deg/s per unit normalized error
constexpr float TRACK_PAN_KD = 8.0f;
constexpr float TRACK_TILT_KP = 85.0f;
constexpr float TRACK_TILT_KD = 7.0f;

constexpr float TRACK_APPROACH_DIST_CM = 30.0f; // Desired target standoff distance
constexpr float TRACK_MIN_SAFE_DIST_CM = 15.0f; // Stop forward TT motion closer than 15 cm
constexpr float TRACK_DRIVE_KP = 0.015f;
constexpr float TRACK_STEER_KP = 0.45f;

/* Learning — On-device intent classifier & bounded NLMS adaptation
   All adaptive parameters are strictly clamped to prevent runaway drift. */
constexpr uint8_t LEARN_MAX_CLASSES = 8;
constexpr uint8_t LEARN_FEATURE_DIM = 4;        // [dist_norm, ir_left, ir_right, aux]
constexpr float LEARN_EMA_ALPHA = 0.25f;        // Online centroid update rate for repeated examples
constexpr float LEARN_MIN_CONFIDENCE = 0.45f;   // Minimum similarity to declare intent match

constexpr float ADAPT_TRIM_RATE = 0.02f;        // NLMS step size for servo steady-state trim
constexpr float ADAPT_TRIM_MAX_DEG = 10.0f;     // Hard safety clamp on learned trim (+/-10 deg)
constexpr float ADAPT_GAIN_MIN = 0.65f;         // Hard safety clamp on adaptive tracking gain scale
constexpr float ADAPT_GAIN_MAX = 1.35f;

/* Sequence Engine — Capacity and bounds */
constexpr uint8_t SEQ_MAX_STEPS = 16;
constexpr uint32_t SEQ_DEFAULT_STEP_TIMEOUT_MS = 5000;
constexpr uint32_t SEQ_MAX_STEP_TIMEOUT_MS = 60000;

}  // namespace onecore
