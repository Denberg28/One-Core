#include "capsule.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "protocol.h"

namespace onecore {

namespace {

int hexNib(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  return -1;
}

bool parseHex4(const char* s, uint16_t& out) {
  uint16_t v = 0;
  for (int i = 0; i < 4; ++i) {
    const int n = hexNib(s[i]);
    if (n < 0) return false;
    v = static_cast<uint16_t>((v << 4) | static_cast<uint16_t>(n));
  }
  out = v;
  return true;
}

const char* findKey(const char* json, size_t len, const char* key) {
  char pat[32];
  const int plen = std::snprintf(pat, sizeof(pat), "\"%s\":", key);
  if (plen <= 0 || static_cast<size_t>(plen) >= sizeof(pat)) return nullptr;
  for (size_t i = 0; i + static_cast<size_t>(plen) <= len; ++i) {
    if (std::memcmp(json + i, pat, static_cast<size_t>(plen)) == 0) {
      const char* p = json + i + plen;
      const char* end = json + len;
      while (p < end && (*p == ' ' || *p == '\t')) ++p;
      return (p < end) ? p : nullptr;
    }
  }
  return nullptr;
}

bool readInt(const char* json, size_t len, const char* key, long& out) {
  const char* p = findKey(json, len, key);
  if (!p) return false;
  char* end = nullptr;
  const long v = std::strtol(p, &end, 10);
  if (end == p) return false;
  out = v;
  return true;
}

bool readStr(const char* json, size_t len, const char* key, char* out,
             size_t cap) {
  const char* p = findKey(json, len, key);
  if (!p || *p != '"') return false;
  ++p;
  const char* end = json + len;
  size_t idx = 0;
  while (p < end && *p != '"') {
    if (*p == '\\' && (p + 1) < end) ++p;
    if (idx + 1 < cap) out[idx++] = *p;
    ++p;
  }
  if (p >= end || *p != '"') return false;
  out[idx] = '\0';
  return true;
}

float clampFinite(float v, float lo, float hi) {
  if (!std::isfinite(v)) return lo;
  if (v < lo) return lo;
  if (v > hi) return hi;
  return v;
}

bool parseFloatToken(const char*& p, float& out, char expected_delim) {
  char* next = nullptr;
  const float v = std::strtof(p, &next);
  if (next == p || !std::isfinite(v)) return false;
  if (expected_delim != '\0' && *next != expected_delim) return false;
  out = v;
  p = (expected_delim != '\0') ? (next + 1) : next;
  return true;
}

bool parseLongToken(const char*& p, long& out, char expected_delim) {
  char* next = nullptr;
  const long v = std::strtol(p, &next, 10);
  if (next == p) return false;
  if (expected_delim != '\0' && *next != expected_delim) return false;
  out = v;
  p = (expected_delim != '\0') ? (next + 1) : next;
  return true;
}

}  // namespace

/* Portability — Encode PersistedBrainState into architecture-independent JSON + CRC16
   Format is identical on ESP32-S3, Android, Windows, and Linux regardless of CPU endianness
   or struct alignment. */
size_t encodeBrainCapsule(const PersistedBrainState& state, char* out,
                          size_t out_cap) {
  if (!out || out_cap < 128) return 0;

  char cls_buf[1024];
  size_t cls_len = 0;
  cls_buf[0] = '\0';
  for (uint8_t i = 0; i < LEARN_MAX_CLASSES; ++i) {
    const IntentPrototype& c = state.classes[i];
    if (!c.active) continue;
    const int n = std::snprintf(
        cls_buf + cls_len, sizeof(cls_buf) - cls_len,
        "%s%u,%u,%u,%u,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%.1f,%.1f,%.2f",
        cls_len > 0 ? ";" : "", static_cast<unsigned>(i),
        static_cast<unsigned>(c.sample_count),
        static_cast<unsigned>(c.reward_count),
        static_cast<unsigned>(c.correction_count), c.centroid[0], c.centroid[1],
        c.centroid[2], c.centroid[3], c.variance[0], c.variance[1],
        c.variance[2], c.variance[3], c.action_pan_deg, c.action_tilt_deg,
        c.action_tt_speed);
    if (n <= 0 || cls_len + static_cast<size_t>(n) >= sizeof(cls_buf)) {
      return 0;
    }
    cls_len += static_cast<size_t>(n);
  }

  char seq_buf[448];
  size_t seq_len = 0;
  seq_buf[0] = '\0';
  for (uint8_t i = 0; i < state.sequence_count && i < SEQ_MAX_STEPS; ++i) {
    const SequenceStep& s = state.sequence_steps[i];
    const int n = std::snprintf(
        seq_buf + seq_len, sizeof(seq_buf) - seq_len, "%s%u,%.2f,%.2f,%lu",
        seq_len > 0 ? ";" : "", static_cast<unsigned>(s.op), s.p1, s.p2,
        static_cast<unsigned long>(s.timeout_ms));
    if (n <= 0 || seq_len + static_cast<size_t>(n) >= sizeof(seq_buf)) {
      return 0;
    }
    seq_len += static_cast<size_t>(n);
  }

  const char* orig =
      (state.origin_platform[0] != '\0') ? state.origin_platform : PLATFORM_NAME;
  const int n = std::snprintf(
      out, out_cap,
      "{\"v\":%u,\"type\":\"capsule\",\"cv\":%u,\"gen\":%u,\"orig\":\"%s\","
      "\"exp\":%lu,\"fbt\":%lu,\"fbp\":%lu,\"lk\":%lu,\"pt\":%.3f,\"tt\":%.3f,"
      "\"gs\":%.3f,\"au\":%lu,\"cls\":\"%s\",\"steps\":\"%s\"}",
      static_cast<unsigned>(PROTO_VERSION),
      static_cast<unsigned>(CAPSULE_VERSION),
      static_cast<unsigned>(state.generation), orig,
      static_cast<unsigned long>(state.experience_samples),
      static_cast<unsigned long>(state.feedback_total),
      static_cast<unsigned long>(state.feedback_positive),
      static_cast<unsigned long>(state.tracking_locks),
      state.adaptive.pan_trim_deg, state.adaptive.tilt_trim_deg,
      state.adaptive.gain_scale,
      static_cast<unsigned long>(state.adaptive.updates), cls_buf, seq_buf);
  if (n <= 0 || static_cast<size_t>(n) >= out_cap) return 0;

  return appendCrcAndNewline(out, static_cast<size_t>(n), out_cap);
}

/* Portability — Verify CRC-16 and decode Brain Capsule into PersistedBrainState
   Rejects corrupt CRC, unsupported capsule version, or malformed syntax without
   mutating caller state. */
bool decodeBrainCapsule(const char* capsule, size_t len,
                        PersistedBrainState& out_state) {
  if (!capsule) return false;
  while (len > 0 &&
         (capsule[len - 1] == '\n' || capsule[len - 1] == '\r' ||
          capsule[len - 1] == ' ')) {
    --len;
  }
  if (len < 12 || len > MAX_CAPSULE_LEN) return false;
  if (capsule[len - 5] != '*') return false;

  uint16_t rx_crc = 0;
  if (!parseHex4(capsule + len - 4, rx_crc)) return false;
  const size_t json_len = len - 5;
  const uint16_t calc_crc =
      crc16Ccitt(reinterpret_cast<const uint8_t*>(capsule), json_len);
  if (rx_crc != calc_crc) return false;
  if (capsule[0] != '{' || capsule[json_len - 1] != '}') return false;

  long cv = 0;
  if (!readInt(capsule, json_len, "cv", cv) || cv != CAPSULE_VERSION) {
    return false;
  }

  PersistedBrainState parsed;
  parsed.magic = 0x4F4E4543;
  parsed.schema_version = 2;

  long gen = 1;
  if (readInt(capsule, json_len, "gen", gen) && gen > 0 && gen < 65000) {
    parsed.generation = static_cast<uint16_t>(gen);
  }
  readStr(capsule, json_len, "orig", parsed.origin_platform,
          sizeof(parsed.origin_platform));

  long tmp = 0;
  if (readInt(capsule, json_len, "exp", tmp) && tmp >= 0) {
    parsed.experience_samples = static_cast<uint32_t>(tmp);
  }
  if (readInt(capsule, json_len, "fbt", tmp) && tmp >= 0) {
    parsed.feedback_total = static_cast<uint32_t>(tmp);
  }
  if (readInt(capsule, json_len, "fbp", tmp) && tmp >= 0) {
    parsed.feedback_positive = static_cast<uint32_t>(tmp);
  }
  if (readInt(capsule, json_len, "lk", tmp) && tmp >= 0) {
    parsed.tracking_locks = static_cast<uint32_t>(tmp);
  }
  if (readInt(capsule, json_len, "au", tmp) && tmp >= 0) {
    parsed.adaptive.updates = static_cast<uint32_t>(tmp);
  }

  auto readFloatKey = [&](const char* k, float& dst) {
    const char* p = findKey(capsule, json_len, k);
    if (!p) return false;
    char* end = nullptr;
    const float v = std::strtof(p, &end);
    if (end == p || !std::isfinite(v)) return false;
    dst = v;
    return true;
  };

  float pt = 0.0f, tt = 0.0f, gs = 1.0f;
  readFloatKey("pt", pt);
  readFloatKey("tt", tt);
  readFloatKey("gs", gs);
  parsed.adaptive.pan_trim_deg =
      clampFinite(pt, -ADAPT_TRIM_MAX_DEG, ADAPT_TRIM_MAX_DEG);
  parsed.adaptive.tilt_trim_deg =
      clampFinite(tt, -ADAPT_TRIM_MAX_DEG, ADAPT_TRIM_MAX_DEG);
  parsed.adaptive.gain_scale = clampFinite(gs, ADAPT_GAIN_MIN, ADAPT_GAIN_MAX);

  // Decode intent prototypes
  char cls_buf[1024] = {0};
  if (readStr(capsule, json_len, "cls", cls_buf, sizeof(cls_buf)) &&
      cls_buf[0] != '\0') {
    const char* p = cls_buf;
    while (*p != '\0') {
      long id = -1, sc = 0, rc = 0, cc = 0;
      float c0 = 0, c1 = 0, c2 = 0, c3 = 0;
      float v0 = LEARN_DEFAULT_VAR, v1 = LEARN_DEFAULT_VAR,
            v2 = LEARN_DEFAULT_VAR, v3 = LEARN_DEFAULT_VAR;
      float pan = SERVO_PAN_NEUTRAL_DEG, tilt = SERVO_TILT_NEUTRAL_DEG, sp = 0;

      if (!parseLongToken(p, id, ',') || !parseLongToken(p, sc, ',') ||
          !parseLongToken(p, rc, ',') || !parseLongToken(p, cc, ',') ||
          !parseFloatToken(p, c0, ',') || !parseFloatToken(p, c1, ',') ||
          !parseFloatToken(p, c2, ',') || !parseFloatToken(p, c3, ',') ||
          !parseFloatToken(p, v0, ',') || !parseFloatToken(p, v1, ',') ||
          !parseFloatToken(p, v2, ',') || !parseFloatToken(p, v3, ',') ||
          !parseFloatToken(p, pan, ',') || !parseFloatToken(p, tilt, ',') ||
          !parseFloatToken(p, sp, '\0')) {
        return false;
      }
      if (id < 0 || id >= LEARN_MAX_CLASSES) return false;

      IntentPrototype& dst = parsed.classes[id];
      dst.active = true;
      dst.sample_count = static_cast<uint16_t>(sc < 0 ? 1 : sc);
      dst.reward_count = static_cast<uint16_t>(rc < 0 ? 0 : rc);
      dst.correction_count = static_cast<uint16_t>(cc < 0 ? 0 : cc);
      dst.centroid[0] = clampFinite(c0, 0.0f, 1.0f);
      dst.centroid[1] = clampFinite(c1, 0.0f, 1.0f);
      dst.centroid[2] = clampFinite(c2, 0.0f, 1.0f);
      dst.centroid[3] = clampFinite(c3, 0.0f, 1.0f);
      dst.variance[0] = clampFinite(v0, LEARN_MIN_VAR, LEARN_MAX_VAR);
      dst.variance[1] = clampFinite(v1, LEARN_MIN_VAR, LEARN_MAX_VAR);
      dst.variance[2] = clampFinite(v2, LEARN_MIN_VAR, LEARN_MAX_VAR);
      dst.variance[3] = clampFinite(v3, LEARN_MIN_VAR, LEARN_MAX_VAR);
      dst.action_pan_deg = clampFinite(pan, SERVO_PAN_MIN_DEG, SERVO_PAN_MAX_DEG);
      dst.action_tilt_deg =
          clampFinite(tilt, SERVO_TILT_MIN_DEG, SERVO_TILT_MAX_DEG);
      dst.action_tt_speed = clampFinite(sp, -TT_MAX_DUTY, TT_MAX_DUTY);

      if (*p == ';') {
        ++p;
      } else if (*p != '\0') {
        return false;
      }
    }
  }

  // Decode sequence steps
  char seq_buf[448] = {0};
  if (readStr(capsule, json_len, "steps", seq_buf, sizeof(seq_buf)) &&
      seq_buf[0] != '\0') {
    const char* p = seq_buf;
    while (*p != '\0') {
      if (parsed.sequence_count >= SEQ_MAX_STEPS) return false;
      long op = 0, to = 5000;
      float p1 = 0.0f, p2 = 0.0f;
      if (!parseLongToken(p, op, ',') || !parseFloatToken(p, p1, ',') ||
          !parseFloatToken(p, p2, ',') || !parseLongToken(p, to, '\0')) {
        return false;
      }
      if (op < 0 || op > 6 || to < 0) return false;
      SequenceStep& s = parsed.sequence_steps[parsed.sequence_count++];
      s.op = static_cast<SequenceOp>(op);
      s.p1 = p1;
      s.p2 = p2;
      s.timeout_ms = static_cast<uint32_t>(to);

      if (*p == ';') {
        ++p;
      } else if (*p != '\0') {
        return false;
      }
    }
  }

  parsed.crc16 = computeStateCrc(parsed);
  out_state = parsed;
  return true;
}

}  // namespace onecore
