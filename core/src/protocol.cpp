#include "protocol.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace onecore {

namespace {

int hexNibble(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  return -1;
}

bool parseHex16(const char* s, uint16_t& out) {
  uint16_t val = 0;
  for (int i = 0; i < 4; ++i) {
    const int n = hexNibble(s[i]);
    if (n < 0) return false;
    val = static_cast<uint16_t>((val << 4) | static_cast<uint16_t>(n));
  }
  out = val;
  return true;
}

const char* findJsonValue(const char* json, size_t json_len, const char* key) {
  char pattern[32];
  const int plen = std::snprintf(pattern, sizeof(pattern), "\"%s\":", key);
  if (plen <= 0 || static_cast<size_t>(plen) >= sizeof(pattern)) return nullptr;

  for (size_t i = 0; i + static_cast<size_t>(plen) <= json_len; ++i) {
    if (std::memcmp(json + i, pattern, static_cast<size_t>(plen)) == 0) {
      const char* p = json + i + plen;
      const char* end = json + json_len;
      while (p < end && (*p == ' ' || *p == '\t')) ++p;
      return (p < end) ? p : nullptr;
    }
  }
  return nullptr;
}

bool readJsonInt(const char* json, size_t json_len, const char* key, long& out) {
  const char* v = findJsonValue(json, json_len, key);
  if (v == nullptr) return false;
  char* endptr = nullptr;
  const long val = std::strtol(v, &endptr, 10);
  if (endptr == v) return false;
  out = val;
  return true;
}

bool readJsonFloat(const char* json, size_t json_len, const char* key,
                   float& out) {
  const char* v = findJsonValue(json, json_len, key);
  if (v == nullptr) return false;
  char* endptr = nullptr;
  const float val = std::strtof(v, &endptr);
  if (endptr == v || !std::isfinite(val)) return false;
  out = val;
  return true;
}

bool readJsonString(const char* json, size_t json_len, const char* key,
                    char* out, size_t out_cap) {
  const char* v = findJsonValue(json, json_len, key);
  if (v == nullptr || *v != '"') return false;
  ++v;
  const char* end = json + json_len;
  size_t idx = 0;
  while (v < end && *v != '"') {
    if (*v == '\\' && (v + 1) < end) ++v;
    if (idx + 1 < out_cap) {
      out[idx++] = *v;
    }
    ++v;
  }
  if (v >= end || *v != '"') return false;
  out[idx] = '\0';
  return true;
}

CommandType parseCommandType(const char* s) {
  if (std::strcmp(s, "hello") == 0) return CommandType::HELLO;
  if (std::strcmp(s, "takeover") == 0) return CommandType::TAKEOVER;
  if (std::strcmp(s, "ping") == 0) return CommandType::PING;
  if (std::strcmp(s, "arm") == 0) return CommandType::ARM;
  if (std::strcmp(s, "disarm") == 0) return CommandType::DISARM;
  if (std::strcmp(s, "estop") == 0) return CommandType::ESTOP;
  if (std::strcmp(s, "clear_fault") == 0) return CommandType::CLEAR_FAULT;
  if (std::strcmp(s, "mode") == 0) return CommandType::MODE;
  if (std::strcmp(s, "cmd") == 0) return CommandType::CMD;
  if (std::strcmp(s, "target") == 0) return CommandType::TARGET;
  if (std::strcmp(s, "learn_sample") == 0) return CommandType::LEARN_SAMPLE;
  if (std::strcmp(s, "learn_reset") == 0) return CommandType::LEARN_RESET;
  if (std::strcmp(s, "learn_feedback") == 0) return CommandType::LEARN_FEEDBACK;
  if (std::strcmp(s, "seq_upload") == 0) return CommandType::SEQ_UPLOAD;
  if (std::strcmp(s, "seq_start") == 0) return CommandType::SEQ_START;
  if (std::strcmp(s, "seq_stop") == 0) return CommandType::SEQ_STOP;
  if (std::strcmp(s, "save_profile") == 0) return CommandType::SAVE_PROFILE;
  if (std::strcmp(s, "status") == 0) return CommandType::STATUS;
  if (std::strcmp(s, "export_capsule") == 0) return CommandType::EXPORT_CAPSULE;
  if (std::strcmp(s, "import_capsule") == 0) return CommandType::IMPORT_CAPSULE;
  if (std::strcmp(s, "merge_capsule") == 0) return CommandType::MERGE_CAPSULE;
  return CommandType::UNKNOWN;
}

bool parseCompactSteps(const char* spec, SequenceStep* out_steps,
                       uint8_t& out_count) {
  out_count = 0;
  const char* p = spec;
  while (*p != '\0') {
    if (out_count >= SEQ_MAX_STEPS) return false;
    char* next = nullptr;
    const long op_val = std::strtol(p, &next, 10);
    if (next == p || *next != ',' || op_val < 0 || op_val > 6) return false;
    p = next + 1;

    const float p1 = std::strtof(p, &next);
    if (next == p || *next != ',' || !std::isfinite(p1)) return false;
    p = next + 1;

    const float p2 = std::strtof(p, &next);
    if (next == p || *next != ',' || !std::isfinite(p2)) return false;
    p = next + 1;

    const long timeout = std::strtol(p, &next, 10);
    if (next == p || timeout < 0) return false;
    p = next;

    SequenceStep s;
    s.op = static_cast<SequenceOp>(op_val);
    s.p1 = p1;
    s.p2 = p2;
    s.timeout_ms = static_cast<uint32_t>(timeout);
    out_steps[out_count++] = s;

    if (*p == ';') {
      ++p;
    } else if (*p != '\0') {
      return false;
    }
  }
  return out_count > 0;
}

}  // namespace

uint16_t crc16Ccitt(const uint8_t* data, size_t len) {
  uint16_t crc = 0xFFFF;
  for (size_t i = 0; i < len; ++i) {
    crc ^= static_cast<uint16_t>(data[i]) << 8;
    for (uint8_t bit = 0; bit < 8; ++bit) {
      if ((crc & 0x8000) != 0) {
        crc = static_cast<uint16_t>((crc << 1) ^ 0x1021);
      } else {
        crc = static_cast<uint16_t>(crc << 1);
      }
    }
  }
  return crc;
}

uint16_t computeStateCrc(const PersistedBrainState& state) {
  PersistedBrainState copy = state;
  copy.crc16 = 0;
  return crc16Ccitt(reinterpret_cast<const uint8_t*>(&copy), sizeof(copy));
}

NackCode parseFrame(const char* line, size_t len, ParsedCommand& out) {
  out = ParsedCommand{};

  while (len > 0 &&
         (line[len - 1] == '\n' || line[len - 1] == '\r' || line[len - 1] == ' ')) {
    --len;
  }
  if (len < 7 || len > MAX_FRAME_LEN) {
    return NackCode::BAD_FORMAT;
  }

  if (line[len - 5] != '*') {
    return NackCode::BAD_CRC;
  }
  uint16_t rx_crc = 0;
  if (!parseHex16(line + len - 4, rx_crc)) {
    return NackCode::BAD_CRC;
  }
  const size_t json_len = len - 5;
  const uint16_t calc_crc =
      crc16Ccitt(reinterpret_cast<const uint8_t*>(line), json_len);
  if (rx_crc != calc_crc) {
    return NackCode::BAD_CRC;
  }

  if (line[0] != '{' || line[json_len - 1] != '}') {
    return NackCode::BAD_FORMAT;
  }

  long v_val = 0;
  if (!readJsonInt(line, json_len, "v", v_val)) {
    return NackCode::BAD_FORMAT;
  }
  if (v_val != PROTO_VERSION) {
    return NackCode::UNSUPPORTED_VERSION;
  }
  out.version = static_cast<uint8_t>(v_val);

  long seq_val = 0;
  if (!readJsonInt(line, json_len, "seq", seq_val) || seq_val < 0) {
    return NackCode::BAD_FORMAT;
  }
  out.seq = static_cast<uint32_t>(seq_val);

  if (!readJsonString(line, json_len, "src", out.src, sizeof(out.src)) ||
      out.src[0] == '\0') {
    return NackCode::BAD_FORMAT;
  }

  char type_buf[24] = {0};
  if (!readJsonString(line, json_len, "type", type_buf, sizeof(type_buf))) {
    return NackCode::BAD_FORMAT;
  }
  out.type = parseCommandType(type_buf);
  if (out.type == CommandType::UNKNOWN) {
    return NackCode::BAD_FORMAT;
  }

  switch (out.type) {
    case CommandType::MODE: {
      char mode_buf[16] = {0};
      if (!readJsonString(line, json_len, "mode", mode_buf, sizeof(mode_buf))) {
        return NackCode::BAD_FORMAT;
      }
      if (std::strcmp(mode_buf, "direct") == 0) {
        out.mode = ControlMode::DIRECT;
      } else if (std::strcmp(mode_buf, "track") == 0) {
        out.mode = ControlMode::TRACK;
      } else if (std::strcmp(mode_buf, "sequence") == 0) {
        out.mode = ControlMode::SEQUENCE;
      } else {
        return NackCode::OUT_OF_RANGE;
      }
      break;
    }

    case CommandType::CMD: {
      if (!readJsonFloat(line, json_len, "pan", out.pan_deg) ||
          !readJsonFloat(line, json_len, "tilt", out.tilt_deg) ||
          !readJsonFloat(line, json_len, "left", out.tt_left) ||
          !readJsonFloat(line, json_len, "right", out.tt_right)) {
        return NackCode::BAD_FORMAT;
      }
      if (out.pan_deg < 0.0f || out.pan_deg > 180.0f ||
          out.tilt_deg < 0.0f || out.tilt_deg > 180.0f ||
          out.tt_left < -1.0f || out.tt_left > 1.0f ||
          out.tt_right < -1.0f || out.tt_right > 1.0f) {
        return NackCode::OUT_OF_RANGE;
      }
      break;
    }

    case CommandType::TARGET: {
      if (!readJsonFloat(line, json_len, "x", out.target_x) ||
          !readJsonFloat(line, json_len, "y", out.target_y) ||
          !readJsonFloat(line, json_len, "conf", out.target_conf)) {
        return NackCode::BAD_FORMAT;
      }
      float dist = 100.0f;
      if (readJsonFloat(line, json_len, "dist", dist)) {
        out.target_dist_cm = dist;
      }
      long approach = 0;
      if (readJsonInt(line, json_len, "approach", approach)) {
        out.track_approach = (approach != 0);
      }
      if (out.target_x < -1.0f || out.target_x > 1.0f ||
          out.target_y < -1.0f || out.target_y > 1.0f ||
          out.target_conf < 0.0f || out.target_conf > 1.0f) {
        return NackCode::OUT_OF_RANGE;
      }
      break;
    }

    case CommandType::LEARN_SAMPLE: {
      long cls = -1;
      if (!readJsonInt(line, json_len, "cls", cls) || cls < 0 ||
          cls >= LEARN_MAX_CLASSES) {
        return NackCode::OUT_OF_RANGE;
      }
      out.learn_class = static_cast<uint8_t>(cls);
      readJsonFloat(line, json_len, "pan", out.pan_deg);
      readJsonFloat(line, json_len, "tilt", out.tilt_deg);
      readJsonFloat(line, json_len, "tt", out.learn_tt_speed);
      long use_live = 1;
      if (readJsonInt(line, json_len, "use_live", use_live)) {
        out.learn_use_live = (use_live != 0);
      }
      if (!out.learn_use_live) {
        if (!readJsonFloat(line, json_len, "f0", out.learn_features[0]) ||
            !readJsonFloat(line, json_len, "f1", out.learn_features[1]) ||
            !readJsonFloat(line, json_len, "f2", out.learn_features[2]) ||
            !readJsonFloat(line, json_len, "f3", out.learn_features[3])) {
          return NackCode::BAD_FORMAT;
        }
      }
      break;
    }

    case CommandType::LEARN_FEEDBACK: {
      long cls = -1;
      long ok = 1;
      if (!readJsonInt(line, json_len, "cls", cls) || cls < 0 ||
          cls >= LEARN_MAX_CLASSES) {
        return NackCode::OUT_OF_RANGE;
      }
      if (!readJsonInt(line, json_len, "ok", ok)) {
        return NackCode::BAD_FORMAT;
      }
      out.learn_class = static_cast<uint8_t>(cls);
      out.feedback_positive = (ok != 0);
      break;
    }

    case CommandType::LEARN_RESET: {
      long all = 1;
      if (readJsonInt(line, json_len, "all", all)) {
        out.learn_reset_all = (all != 0);
      }
      break;
    }

    case CommandType::SEQ_UPLOAD: {
      char steps_buf[448] = {0};
      if (!readJsonString(line, json_len, "steps", steps_buf,
                          sizeof(steps_buf))) {
        return NackCode::BAD_FORMAT;
      }
      if (!parseCompactSteps(steps_buf, out.seq_steps, out.seq_step_count)) {
        return NackCode::BAD_FORMAT;
      }
      break;
    }

    default:
      break;
  }

  return NackCode::OK;
}

size_t appendCrcAndNewline(char* buf, size_t json_len, size_t buf_cap) {
  if (json_len + 7 > buf_cap) return 0;
  const uint16_t crc =
      crc16Ccitt(reinterpret_cast<const uint8_t*>(buf), json_len);
  const int n = std::snprintf(buf + json_len, buf_cap - json_len, "*%04X\n",
                              static_cast<unsigned>(crc));
  if (n <= 0) return 0;
  return json_len + static_cast<size_t>(n);
}

size_t formatAck(char* out, size_t out_cap, uint32_t req_seq, const char* cmd,
                 SystemState state, const char* detail) {
  int n = 0;
  if (detail != nullptr && detail[0] != '\0') {
    n = std::snprintf(
        out, out_cap,
        "{\"v\":%u,\"type\":\"ack\",\"req_seq\":%lu,\"cmd\":\"%s\",\"state\":"
        "\"%s\",\"fw\":\"%s\",\"plat\":\"%s\",\"detail\":\"%s\"}",
        static_cast<unsigned>(PROTO_VERSION),
        static_cast<unsigned long>(req_seq), cmd, stateToString(state),
        FW_VERSION, PLATFORM_NAME, detail);
  } else {
    n = std::snprintf(
        out, out_cap,
        "{\"v\":%u,\"type\":\"ack\",\"req_seq\":%lu,\"cmd\":\"%s\",\"state\":"
        "\"%s\",\"fw\":\"%s\",\"plat\":\"%s\"}",
        static_cast<unsigned>(PROTO_VERSION),
        static_cast<unsigned long>(req_seq), cmd, stateToString(state),
        FW_VERSION, PLATFORM_NAME);
  }
  if (n <= 0 || static_cast<size_t>(n) >= out_cap) return 0;
  return appendCrcAndNewline(out, static_cast<size_t>(n), out_cap);
}

size_t formatNack(char* out, size_t out_cap, uint32_t req_seq, NackCode code,
                  const char* msg) {
  const int n = std::snprintf(
      out, out_cap,
      "{\"v\":%u,\"type\":\"nack\",\"req_seq\":%lu,\"code\":\"%s\",\"msg\":"
      "\"%s\"}",
      static_cast<unsigned>(PROTO_VERSION),
      static_cast<unsigned long>(req_seq), nackToString(code),
      msg ? msg : "");
  if (n <= 0 || static_cast<size_t>(n) >= out_cap) return 0;
  return appendCrcAndNewline(out, static_cast<size_t>(n), out_cap);
}

size_t formatTelemetry(char* out, size_t out_cap, const TelemetrySnapshot& t) {
  const int n = std::snprintf(
      out, out_cap,
      "{\"v\":%u,\"type\":\"telem\",\"up\":%lu,\"state\":\"%s\",\"fault\":"
      "\"%s\",\"auth\":\"%s\",\"bv\":%.2f,\"bw\":%d,\"pan\":%.1f,\"tilt\":%.1f,"
      "\"se\":%d,\"tl\":%.2f,\"tr\":%.2f,\"me\":%d,\"d\":%.1f,\"il\":%.2f,"
      "\"ir\":%.2f,\"ax\":%.2f,\"tk\":%d,\"tc\":%.2f,\"ex\":%.2f,\"ey\":%.2f,"
      "\"ic\":%d,\"if\":%.2f,\"nc\":%u,\"pt\":%.2f,\"tt\":%.2f,\"gs\":%.2f,"
      "\"sa\":%d,\"ss\":%u,\"st\":%u,\"sd\":%d,\"wc\":%lu,\"wl\":%lu,"
      "\"gen\":%u,\"stg\":\"%s\",\"exp\":%lu,\"acc\":%.2f,\"plat\":\"%s\"}",
      static_cast<unsigned>(PROTO_VERSION),
      static_cast<unsigned long>(t.uptime_ms), stateToString(t.state),
      faultToString(t.fault), t.authority, t.sensors.battery_v,
      t.sensors.battery_warn ? 1 : 0, t.actuators.pan_deg, t.actuators.tilt_deg,
      t.actuators.servos_enabled ? 1 : 0, t.actuators.tt_left,
      t.actuators.tt_right, t.actuators.motors_enabled ? 1 : 0,
      t.sensors.distance_cm, t.sensors.ir_left, t.sensors.ir_right,
      t.sensors.aux, t.tracker.locked ? 1 : 0, t.tracker.confidence,
      t.tracker.est_x, t.tracker.est_y, static_cast<int>(t.intent.class_id),
      t.intent.confidence, static_cast<unsigned>(t.learned_class_count),
      t.adaptive.pan_trim_deg, t.adaptive.tilt_trim_deg, t.adaptive.gain_scale,
      t.sequence.active ? 1 : 0, static_cast<unsigned>(t.sequence.current_step),
      static_cast<unsigned>(t.sequence.total_steps),
      t.sequence.completed ? 1 : 0,
      static_cast<unsigned long>(t.wd_cmd_remaining_ms),
      static_cast<unsigned long>(t.wd_link_remaining_ms),
      static_cast<unsigned>(t.growth.generation),
      stageToString(t.growth.stage),
      static_cast<unsigned long>(t.growth.experience_samples),
      t.growth.intent_accuracy, PLATFORM_NAME);
  if (n <= 0 || static_cast<size_t>(n) >= out_cap) return 0;
  return appendCrcAndNewline(out, static_cast<size_t>(n), out_cap);
}

}  // namespace onecore
