#pragma once

#include <cstddef>
#include <cstdint>
#include "one_core_types.h"

/* ============================================================================
   Protocol — Versioned NDJSON + CRC-16/CCITT-FALSE Codec (core/include/protocol.h)
   Wire format: <json_object>*<4_HEX_CRC16>\n (max MAX_FRAME_LEN bytes).
   Protocol v1 (0.2.x additive extensions: learn_feedback, export_capsule,
   import_capsule, and growth telemetry fields). Zero heap allocation.
   ============================================================================ */

namespace onecore {

enum class CommandType : uint8_t {
  UNKNOWN = 0,
  HELLO = 1,
  TAKEOVER = 2,
  PING = 3,
  ARM = 4,
  DISARM = 5,
  ESTOP = 6,
  CLEAR_FAULT = 7,
  MODE = 8,
  CMD = 9,
  TARGET = 10,
  LEARN_SAMPLE = 11,
  LEARN_RESET = 12,
  SEQ_UPLOAD = 13,
  SEQ_START = 14,
  SEQ_STOP = 15,
  SAVE_PROFILE = 16,
  STATUS = 17,
  LEARN_FEEDBACK = 18,
  EXPORT_CAPSULE = 19,
  IMPORT_CAPSULE = 20,
  MERGE_CAPSULE = 21
};

struct ParsedCommand {
  uint8_t version = 0;
  uint32_t seq = 0;
  char src[24] = {0};
  CommandType type = CommandType::UNKNOWN;

  ControlMode mode = ControlMode::DIRECT;
  float pan_deg = SERVO_PAN_NEUTRAL_DEG;
  float tilt_deg = SERVO_TILT_NEUTRAL_DEG;
  float tt_left = 0.0f;
  float tt_right = 0.0f;

  float target_x = 0.0f;
  float target_y = 0.0f;
  float target_dist_cm = 100.0f;
  float target_conf = 0.0f;
  bool track_approach = false;

  uint8_t learn_class = 0;
  bool learn_use_live = true;
  float learn_features[LEARN_FEATURE_DIM] = {0.0f, 0.0f, 0.0f, 0.0f};
  float learn_tt_speed = 0.0f;
  bool learn_reset_all = true;
  bool feedback_positive = true;

  uint8_t seq_step_count = 0;
  SequenceStep seq_steps[SEQ_MAX_STEPS];
};

uint16_t crc16Ccitt(const uint8_t* data, size_t len);
uint16_t computeStateCrc(const PersistedBrainState& state);

NackCode parseFrame(const char* line, size_t len, ParsedCommand& out);

size_t formatAck(char* out, size_t out_cap, uint32_t req_seq, const char* cmd,
                 SystemState state, const char* detail = nullptr);
size_t formatNack(char* out, size_t out_cap, uint32_t req_seq, NackCode code,
                  const char* msg);
size_t formatTelemetry(char* out, size_t out_cap, const TelemetrySnapshot& t);
size_t appendCrcAndNewline(char* buf, size_t json_len, size_t buf_cap);

}  // namespace onecore
