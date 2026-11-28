#pragma once

#include <cstdint>
#include "one_core_config.h"

/* ============================================================================
   One-Core Shared Types (firmware/lib/one_core/one_core_types.h)
   Authoritative enums and POD structs shared across sensing, tracking,
   learning, sequencing, safety, protocol, and HAL layers.
   ============================================================================ */

namespace onecore {

/* State Machine — System safety states
   Transitions are owned exclusively by SafetyController. */
enum class SystemState : uint8_t {
  BOOT = 0,
  IDLE_SAFE = 1,
  ARMED = 2,
  ACTIVE_DIRECT = 3,
  ACTIVE_TRACK = 4,
  ACTIVE_SEQUENCE = 5,
  FAILSAFE = 6
};

/* State Machine — Fault codes
   Non-zero faults hold the controller in FAILSAFE until cleared. */
enum class FaultCode : uint8_t {
  NONE = 0,
  ESTOP = 1,
  LINK_TIMEOUT = 2,
  LOW_BATTERY = 3,
  SENSOR_FAULT = 4,
  INTERNAL_ERROR = 5
};

/* Control — Operating modes when armed */
enum class ControlMode : uint8_t {
  DIRECT = 0,
  TRACK = 1,
  SEQUENCE = 2
};

/* Sequence Engine — Supported step operations */
enum class SequenceOp : uint8_t {
  NOP = 0,
  MOVE_SERVO = 1,     // p1 = pan_deg, p2 = tilt_deg
  DRIVE_TT = 2,       // p1 = left [-1..1], p2 = right [-1..1]
  TRACK_TARGET = 3,   // p1 = required_lock_ms, p2 = approach_enable (0/1)
  WAIT_MS = 4,        // p1 = duration_ms
  WAIT_SENSOR_LT = 5, // p1 = distance_threshold_cm
  WAIT_INTENT = 6     // p1 = intent_class_id [0..7], p2 = min_confidence [0..1]
};

/* Protocol — NACK error codes returned on rejected frames */
enum class NackCode : uint8_t {
  OK = 0,
  BAD_CRC = 1,
  BAD_FORMAT = 2,
  UNSUPPORTED_VERSION = 3,
  STALE_SEQ = 4,
  AUTHORITY_CONFLICT = 5,
  INVALID_STATE = 6,
  OUT_OF_RANGE = 7,
  FAULT_ACTIVE = 8,
  CAPACITY_EXCEEDED = 9
};

/* Sensing — Raw hardware sensor reading before filtering */
struct SensorRaw {
  float distance_cm = 200.0f;  // Ultrasonic / ToF range in cm (0..400)
  float ir_left = 0.0f;        // Normalized [0..1] left IR/proximity
  float ir_right = 0.0f;       // Normalized [0..1] right IR/proximity
  float aux = 0.0f;            // Normalized [0..1] auxiliary analog input
  float battery_v = BATTERY_NOMINAL_V;
  bool distance_valid = true;
};

/* Sensing — Filtered sensor state and normalized ML feature vector */
struct SensorFiltered {
  float distance_cm = 200.0f;
  float ir_left = 0.0f;
  float ir_right = 0.0f;
  float aux = 0.0f;
  float battery_v = BATTERY_NOMINAL_V;
  bool battery_warn = false;
  bool battery_critical = false;
  float battery_comp_scale = 1.0f;  // Motor voltage sag compensation factor
  float features[LEARN_FEATURE_DIM] = {0.0f, 0.0f, 0.0f, 0.0f};
};

/* Tracking — External or sensor-derived target observation */
struct TargetObservation {
  float err_x = 0.0f;          // Normalized horizontal error [-1..1] (+right)
  float err_y = 0.0f;          // Normalized vertical error [-1..1] (+up)
  float distance_cm = 100.0f;
  float confidence = 0.0f;     // [0..1]
  uint32_t timestamp_ms = 0;
  bool valid = false;
};

/* Tracking — Estimator and lock status */
struct TrackerState {
  float est_x = 0.0f;
  float est_y = 0.0f;
  float vel_x = 0.0f;
  float vel_y = 0.0f;
  float confidence = 0.0f;
  bool target_visible = false;
  bool locked = false;
  uint32_t lock_duration_ms = 0;
};

/* Learning — Single learned intent prototype */
struct IntentPrototype {
  bool active = false;
  uint16_t sample_count = 0;
  float centroid[LEARN_FEATURE_DIM] = {0.0f, 0.0f, 0.0f, 0.0f};
  float action_pan_deg = SERVO_PAN_NEUTRAL_DEG;
  float action_tilt_deg = SERVO_TILT_NEUTRAL_DEG;
  float action_tt_speed = 0.0f;
};

/* Learning — Classification output */
struct IntentPrediction {
  int8_t class_id = -1;        // -1 = unknown / no match
  float confidence = 0.0f;
  float distance = 999.0f;
  float suggested_pan_deg = SERVO_PAN_NEUTRAL_DEG;
  float suggested_tilt_deg = SERVO_TILT_NEUTRAL_DEG;
  float suggested_tt_speed = 0.0f;
};

/* Learning — Bounded online adaptive control parameters */
struct AdaptiveParams {
  float pan_trim_deg = 0.0f;
  float tilt_trim_deg = 0.0f;
  float gain_scale = 1.0f;
  uint32_t updates = 0;
};

/* Sequence Engine — Single step definition */
struct SequenceStep {
  SequenceOp op = SequenceOp::NOP;
  float p1 = 0.0f;
  float p2 = 0.0f;
  uint32_t timeout_ms = SEQ_DEFAULT_STEP_TIMEOUT_MS;
};

/* Sequence Engine — Live execution status */
struct SequenceStatus {
  bool active = false;
  bool completed = false;
  bool timed_out = false;
  uint8_t current_step = 0;
  uint8_t total_steps = 0;
  uint32_t step_elapsed_ms = 0;
};

/* Actuators — Requested unguarded target command */
struct ActuatorCommand {
  float pan_deg = SERVO_PAN_NEUTRAL_DEG;
  float tilt_deg = SERVO_TILT_NEUTRAL_DEG;
  float tt_left = 0.0f;        // [-1.0 .. +1.0]
  float tt_right = 0.0f;       // [-1.0 .. +1.0]
};

/* Actuators — Final safety-enforced hardware outputs */
struct ActuatorOutput {
  float pan_deg = SERVO_PAN_NEUTRAL_DEG;
  float tilt_deg = SERVO_TILT_NEUTRAL_DEG;
  bool servos_enabled = false;
  float tt_left = 0.0f;        // [-TT_MAX_DUTY .. +TT_MAX_DUTY], 0 = COAST
  float tt_right = 0.0f;       // [-TT_MAX_DUTY .. +TT_MAX_DUTY], 0 = COAST
  bool motors_enabled = false;
};

/* Telemetry — Complete snapshot emitted at TELEMETRY_PERIOD_MS */
struct TelemetrySnapshot {
  uint32_t uptime_ms = 0;
  SystemState state = SystemState::BOOT;
  FaultCode fault = FaultCode::NONE;
  char authority[24] = {0};
  SensorFiltered sensors;
  ActuatorOutput actuators;
  TrackerState tracker;
  IntentPrediction intent;
  AdaptiveParams adaptive;
  uint8_t learned_class_count = 0;
  SequenceStatus sequence;
  uint32_t wd_cmd_remaining_ms = 0;
  uint32_t wd_link_remaining_ms = 0;
};

/* Persistence — Serialized local state saved to NVS / local storage */
struct PersistedBrainState {
  uint32_t magic = 0x4F4E4543;  // "ONEC"
  uint16_t schema_version = 1;
  uint16_t crc16 = 0;
  IntentPrototype classes[LEARN_MAX_CLASSES];
  AdaptiveParams adaptive;
  uint8_t sequence_count = 0;
  SequenceStep sequence_steps[SEQ_MAX_STEPS];
};

/* Utility — String conversions for protocol & diagnostics */
inline const char* stateToString(SystemState s) {
  switch (s) {
    case SystemState::BOOT: return "BOOT";
    case SystemState::IDLE_SAFE: return "IDLE_SAFE";
    case SystemState::ARMED: return "ARMED";
    case SystemState::ACTIVE_DIRECT: return "ACTIVE_DIRECT";
    case SystemState::ACTIVE_TRACK: return "ACTIVE_TRACK";
    case SystemState::ACTIVE_SEQUENCE: return "ACTIVE_SEQUENCE";
    case SystemState::FAILSAFE: return "FAILSAFE";
  }
  return "UNKNOWN";
}

inline const char* faultToString(FaultCode f) {
  switch (f) {
    case FaultCode::NONE: return "NONE";
    case FaultCode::ESTOP: return "ESTOP";
    case FaultCode::LINK_TIMEOUT: return "LINK_TIMEOUT";
    case FaultCode::LOW_BATTERY: return "LOW_BATTERY";
    case FaultCode::SENSOR_FAULT: return "SENSOR_FAULT";
    case FaultCode::INTERNAL_ERROR: return "INTERNAL_ERROR";
  }
  return "UNKNOWN";
}

inline const char* nackToString(NackCode c) {
  switch (c) {
    case NackCode::OK: return "OK";
    case NackCode::BAD_CRC: return "BAD_CRC";
    case NackCode::BAD_FORMAT: return "BAD_FORMAT";
    case NackCode::UNSUPPORTED_VERSION: return "UNSUPPORTED_VERSION";
    case NackCode::STALE_SEQ: return "STALE_SEQ";
    case NackCode::AUTHORITY_CONFLICT: return "AUTHORITY_CONFLICT";
    case NackCode::INVALID_STATE: return "INVALID_STATE";
    case NackCode::OUT_OF_RANGE: return "OUT_OF_RANGE";
    case NackCode::FAULT_ACTIVE: return "FAULT_ACTIVE";
    case NackCode::CAPACITY_EXCEEDED: return "CAPACITY_EXCEEDED";
  }
  return "UNKNOWN";
}

}  // namespace onecore
