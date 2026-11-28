#pragma once

#include <cstdint>
#include "one_core_config.h"

/* ============================================================================
   One-Core Shared Types (core/include/one_core_types.h)
   Authoritative enums, sensor/tracker/learner/growth structs, and persistence
   models shared across ESP32-S3, Linux, Windows, and Android.
   ============================================================================ */

namespace onecore {

/* State Machine — System safety states */
enum class SystemState : uint8_t {
  BOOT = 0,
  IDLE_SAFE = 1,
  ARMED = 2,
  ACTIVE_DIRECT = 3,
  ACTIVE_TRACK = 4,
  ACTIVE_SEQUENCE = 5,
  FAILSAFE = 6
};

/* State Machine — Fault codes */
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

/* Protocol — NACK error codes */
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

/* Incubation — Measurable growth maturity stage */
enum class IncubationStage : uint8_t {
  SEED = 0,       // Fresh module, no learned intents yet
  SPROUTING = 1,  // Initial intent prototypes taught
  ADAPTING = 2,   // Reinforcement + online tracking adaptation active
  INCUBATED = 3   // Meets accuracy, lock, experience, and safety criteria
};

/* Sensing — Raw hardware or simulated sensor reading */
struct SensorRaw {
  float distance_cm = 200.0f;
  float ir_left = 0.0f;
  float ir_right = 0.0f;
  float aux = 0.0f;
  float battery_v = BATTERY_NOMINAL_V;
  bool distance_valid = true;
};

/* Sensing — Filtered sensor state and normalized 4D ML feature vector */
struct SensorFiltered {
  float distance_cm = 200.0f;
  float ir_left = 0.0f;
  float ir_right = 0.0f;
  float aux = 0.0f;
  float battery_v = BATTERY_NOMINAL_V;
  bool battery_warn = false;
  bool battery_critical = false;
  float battery_comp_scale = 1.0f;
  float features[LEARN_FEATURE_DIM] = {0.0f, 0.0f, 0.0f, 0.0f};
};

/* Tracking — Target observation */
struct TargetObservation {
  float err_x = 0.0f;
  float err_y = 0.0f;
  float distance_cm = 100.0f;
  float confidence = 0.0f;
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

/* Learning — Growing intent prototype with online Welford mean & variance */
struct IntentPrototype {
  bool active = false;
  uint16_t sample_count = 0;
  uint16_t reward_count = 0;
  uint16_t correction_count = 0;
  float centroid[LEARN_FEATURE_DIM] = {0.0f, 0.0f, 0.0f, 0.0f};
  float variance[LEARN_FEATURE_DIM] = {
      LEARN_DEFAULT_VAR, LEARN_DEFAULT_VAR, LEARN_DEFAULT_VAR, LEARN_DEFAULT_VAR};
  float action_pan_deg = SERVO_PAN_NEUTRAL_DEG;
  float action_tilt_deg = SERVO_TILT_NEUTRAL_DEG;
  float action_tt_speed = 0.0f;
};

/* Learning — Classification output */
struct IntentPrediction {
  int8_t class_id = -1;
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

/* Incubation — Live growth & transfer lineage metrics */
struct GrowthMetrics {
  uint16_t generation = 1;
  char origin_platform[16] = {0};
  IncubationStage stage = IncubationStage::SEED;
  uint32_t experience_samples = 0;
  uint32_t feedback_total = 0;
  uint32_t feedback_positive = 0;
  float intent_accuracy = 0.0f;
  uint32_t tracking_locks = 0;
  uint8_t active_classes = 0;
  bool safety_bounds_ok = true;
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

/* Actuators — Requested & safety-enforced outputs */
struct ActuatorCommand {
  float pan_deg = SERVO_PAN_NEUTRAL_DEG;
  float tilt_deg = SERVO_TILT_NEUTRAL_DEG;
  float tt_left = 0.0f;
  float tt_right = 0.0f;
};

struct ActuatorOutput {
  float pan_deg = SERVO_PAN_NEUTRAL_DEG;
  float tilt_deg = SERVO_TILT_NEUTRAL_DEG;
  bool servos_enabled = false;
  float tt_left = 0.0f;
  float tt_right = 0.0f;
  bool motors_enabled = false;
};

/* Telemetry — Complete snapshot emitted at 10 Hz or on demand */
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
  GrowthMetrics growth;
  SequenceStatus sequence;
  uint32_t wd_cmd_remaining_ms = 0;
  uint32_t wd_link_remaining_ms = 0;
};

/* Local NVS Persistence — Native binary snapshot (schema v2) */
struct PersistedBrainState {
  uint32_t magic = 0x4F4E4543;  // "ONEC"
  uint16_t schema_version = 2;
  uint16_t crc16 = 0;
  uint16_t generation = 1;
  char origin_platform[16] = {0};
  uint32_t experience_samples = 0;
  uint32_t feedback_total = 0;
  uint32_t feedback_positive = 0;
  uint32_t tracking_locks = 0;
  IntentPrototype classes[LEARN_MAX_CLASSES];
  AdaptiveParams adaptive;
  uint8_t sequence_count = 0;
  SequenceStep sequence_steps[SEQ_MAX_STEPS];
};

/* Utility — String conversions */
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

inline const char* stageToString(IncubationStage stg) {
  switch (stg) {
    case IncubationStage::SEED: return "SEED";
    case IncubationStage::SPROUTING: return "SPROUTING";
    case IncubationStage::ADAPTING: return "ADAPTING";
    case IncubationStage::INCUBATED: return "INCUBATED";
  }
  return "SEED";
}

}  // namespace onecore
