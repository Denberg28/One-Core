#include <unity.h>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

#include "one_core_brain.h"
#include "one_core_config.h"
#include "protocol.h"

/* ============================================================================
   One-Core Native Unit & Regression Test Suite (test_one_core/test_main.cpp)
   Verifies Gates B & C on the exact C++17 brain compiled for ESP32-S3:
   - CRC-16/CCITT-FALSE standard check vector & frame rejection
   - Sensor median spike rejection, EMA smoothing, and battery debounce/hysteresis
   - Authority exclusivity, explicit takeover, stale seq, and universal E-STOP
   - Motion command freshness vs. unrelated ping keepalive watchdogs
   - TT motor reversal dead-time interlock and servo slew/bounds
   - Alpha-beta target tracking lock, lost-target stop, and bounded NLMS adaptation
   - On-device nearest-centroid intent learning & local persistence round-trip
   - Deterministic sequential task execution, obstacle stop, and abort on fault
   ============================================================================ */

using namespace onecore;

namespace {

class MemoryPersistence : public PersistenceBackend {
 public:
  bool has_data = false;
  PersistedBrainState stored;

  bool save(const PersistedBrainState& state) override {
    stored = state;
    has_data = true;
    return true;
  }

  bool load(PersistedBrainState& out_state) override {
    if (!has_data) return false;
    out_state = stored;
    return true;
  }
};

std::string buildSignedFrame(const char* json) {
  char buf[MAX_FRAME_LEN + 16];
  const size_t len = std::strlen(json);
  std::memcpy(buf, json, len);
  const size_t total = appendCrcAndNewline(buf, len, sizeof(buf));
  return std::string(buf, total);
}

std::string sendCmd(OneCoreBrain& brain, const char* json, uint32_t now_ms) {
  const std::string frame = buildSignedFrame(json);
  char resp[MAX_FRAME_LEN + 16] = {0};
  const size_t rlen =
      brain.handleFrame(frame.c_str(), frame.size(), now_ms, resp, sizeof(resp));
  return std::string(resp, rlen);
}

SensorRaw nominalSensors(float dist_cm = 80.0f, float batt_v = 7.6f) {
  SensorRaw s;
  s.distance_cm = dist_cm;
  s.distance_valid = true;
  s.ir_left = 0.2f;
  s.ir_right = 0.2f;
  s.aux = 0.1f;
  s.battery_v = batt_v;
  return s;
}

}  // namespace

void setUp() {}
void tearDown() {}

void test_crc16_standard_vector() {
  const char* vec = "123456789";
  const uint16_t crc =
      crc16Ccitt(reinterpret_cast<const uint8_t*>(vec), std::strlen(vec));
  TEST_ASSERT_EQUAL_HEX16(0x29B1, crc);
}

void test_protocol_rejects_bad_crc_and_wrong_version() {
  ParsedCommand cmd;
  const char* bad_crc = "{\"v\":1,\"seq\":1,\"src\":\"a1\",\"type\":\"ping\"}*0000\n";
  TEST_ASSERT_EQUAL(NackCode::BAD_CRC,
                    parseFrame(bad_crc, std::strlen(bad_crc), cmd));

  const std::string bad_ver =
      buildSignedFrame("{\"v\":99,\"seq\":1,\"src\":\"a1\",\"type\":\"ping\"}");
  TEST_ASSERT_EQUAL(NackCode::UNSUPPORTED_VERSION,
                    parseFrame(bad_ver.c_str(), bad_ver.size(), cmd));
}

void test_sensor_spike_rejection_and_battery_failsafe_hysteresis() {
  OneCoreBrain brain;
  brain.init(0);

  // Establish clean 60 cm baseline
  for (uint32_t t = 0; t < 200; t += 20) {
    brain.tick(t, nominalSensors(60.0f, 7.6f));
  }
  TEST_ASSERT_FLOAT_WITHIN(2.0f, 60.0f, brain.sensors().distance_cm);

  // Single 350 cm ultrasonic spike must be suppressed by 5-point median
  brain.tick(220, nominalSensors(350.0f, 7.6f));
  TEST_ASSERT_FLOAT_WITHIN(3.0f, 60.0f, brain.sensors().distance_cm);

  // Claim authority & arm
  sendCmd(brain, "{\"v\":1,\"seq\":1,\"src\":\"a1\",\"type\":\"hello\"}", 240);
  sendCmd(brain, "{\"v\":1,\"seq\":2,\"src\":\"a1\",\"type\":\"arm\"}", 260);
  TEST_ASSERT_EQUAL(SystemState::ARMED, brain.state());

  // Brief low-voltage dip (< 500 ms debounce) must NOT trigger critical cutoff
  brain.tick(300, nominalSensors(60.0f, 6.2f));
  brain.tick(400, nominalSensors(60.0f, 7.5f));
  TEST_ASSERT_EQUAL(SystemState::ARMED, brain.state());

  // Sustained low voltage below 6.4 V for > 500 ms must trigger FAILSAFE_LOW_BATTERY
  for (uint32_t t = 500; t <= 1400; t += 20) {
    if (t % 200 == 0) {
      char ping[128];
      std::snprintf(ping, sizeof(ping),
                    "{\"v\":1,\"seq\":%lu,\"src\":\"a1\",\"type\":\"ping\"}",
                    static_cast<unsigned long>(10 + t / 20));
      sendCmd(brain, ping, t);
    }
    brain.tick(t, nominalSensors(60.0f, 6.0f));
  }
  TEST_ASSERT_EQUAL(SystemState::FAILSAFE, brain.state());
  TEST_ASSERT_EQUAL(FaultCode::LOW_BATTERY, brain.fault());

  // clear_fault must be rejected while battery still critical
  std::string r = sendCmd(
      brain, "{\"v\":1,\"seq\":200,\"src\":\"a1\",\"type\":\"clear_fault\"}",
      1420);
  TEST_ASSERT_TRUE(r.find("FAULT_ACTIVE") != std::string::npos);

  // Raise battery above recovery hysteresis (6.6 V) and clear fault -> IDLE_SAFE (NOT ARMED!)
  for (uint32_t t = 1440; t <= 2000; t += 20) {
    brain.tick(t, nominalSensors(60.0f, 7.4f));
  }
  r = sendCmd(brain,
              "{\"v\":1,\"seq\":201,\"src\":\"a1\",\"type\":\"clear_fault\"}",
              2020);
  TEST_ASSERT_TRUE(r.find("\"type\":\"ack\"") != std::string::npos);
  TEST_ASSERT_EQUAL(SystemState::IDLE_SAFE, brain.state());
}

void test_authority_conflict_takeover_stale_seq_and_universal_estop() {
  OneCoreBrain brain;
  brain.init(0);

  // Client A claims authority and arms
  sendCmd(brain, "{\"v\":1,\"seq\":1,\"src\":\"clientA\",\"type\":\"hello\"}", 10);
  sendCmd(brain, "{\"v\":1,\"seq\":2,\"src\":\"clientA\",\"type\":\"arm\"}", 20);
  TEST_ASSERT_EQUAL(SystemState::ARMED, brain.state());

  // Stale / duplicate seq rejected
  std::string r = sendCmd(
      brain, "{\"v\":1,\"seq\":2,\"src\":\"clientA\",\"type\":\"ping\"}", 30);
  TEST_ASSERT_TRUE(r.find("STALE_SEQ") != std::string::npos);

  // Competing Client B hello rejected without takeover
  r = sendCmd(brain,
              "{\"v\":1,\"seq\":1,\"src\":\"clientB\",\"type\":\"hello\"}", 40);
  TEST_ASSERT_TRUE(r.find("AUTHORITY_CONFLICT") != std::string::npos);

  // Explicit takeover by Client B succeeds and forces IDLE_SAFE (never stays armed!)
  r = sendCmd(brain,
              "{\"v\":1,\"seq\":2,\"src\":\"clientB\",\"type\":\"takeover\"}",
              50);
  TEST_ASSERT_TRUE(r.find("\"type\":\"ack\"") != std::string::npos);
  TEST_ASSERT_EQUAL(SystemState::IDLE_SAFE, brain.state());

  // Re-arm by Client B, then E-STOP from ANY client (Client C) overrides immediately
  sendCmd(brain, "{\"v\":1,\"seq\":3,\"src\":\"clientB\",\"type\":\"arm\"}", 60);
  TEST_ASSERT_EQUAL(SystemState::ARMED, brain.state());

  r = sendCmd(brain,
              "{\"v\":1,\"seq\":99,\"src\":\"clientC\",\"type\":\"estop\"}", 70);
  TEST_ASSERT_TRUE(r.find("\"type\":\"ack\"") != std::string::npos);
  TEST_ASSERT_EQUAL(SystemState::FAILSAFE, brain.state());
  TEST_ASSERT_EQUAL(FaultCode::ESTOP, brain.fault());
}

void test_ping_does_not_sustain_stale_motion_and_link_loss_triggers_failsafe() {
  OneCoreBrain brain;
  brain.init(0);

  sendCmd(brain, "{\"v\":1,\"seq\":1,\"src\":\"a1\",\"type\":\"hello\"}", 0);
  sendCmd(brain, "{\"v\":1,\"seq\":2,\"src\":\"a1\",\"type\":\"arm\"}", 20);
  sendCmd(brain,
          "{\"v\":1,\"seq\":3,\"src\":\"a1\",\"type\":\"cmd\",\"pan\":110,"
          "\"tilt\":90,\"left\":0.5,\"right\":0.5}",
          40);
  ActuatorOutput out = brain.tick(60, nominalSensors());
  TEST_ASSERT_EQUAL(SystemState::ACTIVE_DIRECT, brain.state());
  TEST_ASSERT_TRUE(out.motors_enabled);

  // Send only pings for 600 ms (> CMD_TIMEOUT_MS = 500 ms)
  sendCmd(brain, "{\"v\":1,\"seq\":4,\"src\":\"a1\",\"type\":\"ping\"}", 300);
  sendCmd(brain, "{\"v\":1,\"seq\":5,\"src\":\"a1\",\"type\":\"ping\"}", 560);
  out = brain.tick(580, nominalSensors());

  // Unrelated ping MUST NOT keep direct TT motors spinning!
  TEST_ASSERT_EQUAL(SystemState::ARMED, brain.state());
  TEST_ASSERT_FALSE(out.motors_enabled);
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, out.tt_left);

  // Now cease ALL traffic past LINK_TIMEOUT_MS (1500 ms) -> FAILSAFE
  out = brain.tick(2200, nominalSensors());
  TEST_ASSERT_EQUAL(SystemState::FAILSAFE, brain.state());
  TEST_ASSERT_EQUAL(FaultCode::LINK_TIMEOUT, brain.fault());
  TEST_ASSERT_FALSE(out.servos_enabled);
  TEST_ASSERT_FALSE(out.motors_enabled);
}

void test_tt_motor_reversal_deadtime_interlock() {
  OneCoreBrain brain;
  brain.init(0);

  sendCmd(brain, "{\"v\":1,\"seq\":1,\"src\":\"a1\",\"type\":\"hello\"}", 0);
  sendCmd(brain, "{\"v\":1,\"seq\":2,\"src\":\"a1\",\"type\":\"arm\"}", 20);

  // Ramp forward
  uint32_t seq = 3;
  ActuatorOutput out;
  for (uint32_t t = 40; t <= 240; t += 20) {
    char cmd[128];
    std::snprintf(cmd, sizeof(cmd),
                  "{\"v\":1,\"seq\":%lu,\"src\":\"a1\",\"type\":\"cmd\","
                  "\"pan\":90,\"tilt\":90,\"left\":0.5,\"right\":0.5}",
                  static_cast<unsigned long>(seq++));
    sendCmd(brain, cmd, t);
    out = brain.tick(t, nominalSensors());
  }
  TEST_ASSERT_TRUE(out.tt_left > 0.2f);

  // Immediately command full reverse: must dwell at 0.0 (coast) for TT_REVERSAL_DEADTIME_MS (120 ms)
  char rev[128];
  std::snprintf(rev, sizeof(rev),
                "{\"v\":1,\"seq\":%lu,\"src\":\"a1\",\"type\":\"cmd\","
                "\"pan\":90,\"tilt\":90,\"left\":-0.5,\"right\":-0.5}",
                static_cast<unsigned long>(seq++));
  sendCmd(brain, rev, 260);
  out = brain.tick(260, nominalSensors());
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, out.tt_left);

  out = brain.tick(340, nominalSensors());  // 80 ms elapsed < 120 ms
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, out.tt_left);

  // Refresh command and cross 120 ms dead-time -> reverse now allowed
  std::snprintf(rev, sizeof(rev),
                "{\"v\":1,\"seq\":%lu,\"src\":\"a1\",\"type\":\"cmd\","
                "\"pan\":90,\"tilt\":90,\"left\":-0.5,\"right\":-0.5}",
                static_cast<unsigned long>(seq++));
  sendCmd(brain, rev, 400);
  out = brain.tick(400, nominalSensors());
  TEST_ASSERT_TRUE(out.tt_left < 0.0f);
}

void test_tracking_lock_bounded_adaptation_and_lost_target_stop() {
  OneCoreBrain brain;
  brain.init(0);

  sendCmd(brain, "{\"v\":1,\"seq\":1,\"src\":\"a1\",\"type\":\"hello\"}", 0);
  sendCmd(brain, "{\"v\":1,\"seq\":2,\"src\":\"a1\",\"type\":\"arm\"}", 20);
  sendCmd(brain,
          "{\"v\":1,\"seq\":3,\"src\":\"a1\",\"type\":\"mode\",\"mode\":"
          "\"track\"}",
          40);

  // Feed simulated closed-loop target at pan=115 deg, tilt=80 deg
  uint32_t seq = 4;
  float target_pan = 115.0f;
  float target_tilt = 80.0f;
  ActuatorOutput out;
  for (uint32_t t = 60; t <= 2500; t += 20) {
    const float err_x = (target_pan - out.pan_deg) / 60.0f;
    const float err_y = (target_tilt - out.tilt_deg) / 60.0f;
    const float cx = (err_x > 1.0f) ? 1.0f : ((err_x < -1.0f) ? -1.0f : err_x);
    const float cy = (err_y > 1.0f) ? 1.0f : ((err_y < -1.0f) ? -1.0f : err_y);
    char tcmd[160];
    std::snprintf(tcmd, sizeof(tcmd),
                  "{\"v\":1,\"seq\":%lu,\"src\":\"a1\",\"type\":\"target\","
                  "\"x\":%.4f,\"y\":%.4f,\"dist\":45.0,\"conf\":0.92,\"approach\":1}",
                  static_cast<unsigned long>(seq++), cx, cy);
    sendCmd(brain, tcmd, t);
    out = brain.tick(t, nominalSensors(45.0f, 7.6f));
  }

  TEST_ASSERT_TRUE(brain.tracker().locked);
  TEST_ASSERT_FLOAT_WITHIN(3.0f, target_pan, out.pan_deg);
  TEST_ASSERT_FLOAT_WITHIN(3.0f, target_tilt, out.tilt_deg);

  // Adaptive trim and gain must remain strictly inside hard safety clamps
  TEST_ASSERT_TRUE(std::fabs(brain.adaptive().pan_trim_deg) <= ADAPT_TRIM_MAX_DEG);
  TEST_ASSERT_TRUE(std::fabs(brain.adaptive().tilt_trim_deg) <= ADAPT_TRIM_MAX_DEG);
  TEST_ASSERT_TRUE(brain.adaptive().gain_scale >= ADAPT_GAIN_MIN &&
                   brain.adaptive().gain_scale <= ADAPT_GAIN_MAX);

  // Stop target updates past TRACK_LOST_TIMEOUT_MS (800 ms) while keeping link alive
  for (uint32_t t = 2520; t <= 3500; t += 20) {
    if (t % 200 == 0) {
      char ping[128];
      std::snprintf(ping, sizeof(ping),
                    "{\"v\":1,\"seq\":%lu,\"src\":\"a1\",\"type\":\"ping\"}",
                    static_cast<unsigned long>(seq++));
      sendCmd(brain, ping, t);
    }
    out = brain.tick(t, nominalSensors(45.0f, 7.6f));
  }
  TEST_ASSERT_FALSE(brain.tracker().target_visible);
  TEST_ASSERT_FALSE(brain.tracker().locked);
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, out.tt_left);
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, out.tt_right);
}

void test_learning_persistence_and_sequential_execution() {
  MemoryPersistence store;
  OneCoreBrain brain;
  brain.init(0, &store);

  sendCmd(brain, "{\"v\":1,\"seq\":1,\"src\":\"a1\",\"type\":\"hello\"}", 0);

  // Teach Intent 0 (near object on left IR) and Intent 1 (far object on right IR)
  sendCmd(brain,
          "{\"v\":1,\"seq\":2,\"src\":\"a1\",\"type\":\"learn_sample\","
          "\"cls\":0,\"use_live\":0,\"f0\":0.15,\"f1\":0.85,\"f2\":0.10,"
          "\"f3\":0.05,\"pan\":120,\"tilt\":85,\"tt\":0.3}",
          20);
  sendCmd(brain,
          "{\"v\":1,\"seq\":3,\"src\":\"a1\",\"type\":\"learn_sample\","
          "\"cls\":1,\"use_live\":0,\"f0\":0.75,\"f1\":0.10,\"f2\":0.90,"
          "\"f3\":0.10,\"pan\":60,\"tilt\":95,\"tt\":-0.2}",
          40);
  TEST_ASSERT_EQUAL(2, brain.learnedClassCount());

  // Upload a 3-step sequence: WAIT_INTENT(0) -> MOVE_SERVO(120, 85) -> WAIT_MS(100)
  std::string r = sendCmd(
      brain,
      "{\"v\":1,\"seq\":4,\"src\":\"a1\",\"type\":\"seq_upload\","
      "\"steps\":\"6,0,0.5,3000;1,120,85,3000;4,100,0,1000\"}",
      60);
  TEST_ASSERT_TRUE(r.find("\"type\":\"ack\"") != std::string::npos);

  // Save locally & reboot into a brand-new OneCoreBrain instance
  r = sendCmd(brain,
              "{\"v\":1,\"seq\":5,\"src\":\"a1\",\"type\":\"save_profile\"}", 80);
  TEST_ASSERT_TRUE(r.find("saved") != std::string::npos);

  OneCoreBrain rebooted;
  rebooted.init(1000, &store);
  TEST_ASSERT_EQUAL(SystemState::IDLE_SAFE, rebooted.state());  // Never auto-arms on reboot
  TEST_ASSERT_EQUAL(2, rebooted.learnedClassCount());

  // Re-establish authority, arm, start loaded sequence
  sendCmd(rebooted, "{\"v\":1,\"seq\":1,\"src\":\"a1\",\"type\":\"hello\"}",
          1020);
  sendCmd(rebooted, "{\"v\":1,\"seq\":2,\"src\":\"a1\",\"type\":\"arm\"}",
          1040);
  r = sendCmd(rebooted,
              "{\"v\":1,\"seq\":3,\"src\":\"a1\",\"type\":\"seq_start\"}", 1060);
  TEST_ASSERT_TRUE(r.find("\"type\":\"ack\"") != std::string::npos);
  TEST_ASSERT_EQUAL(SystemState::ACTIVE_SEQUENCE, rebooted.state());

  // Present matching Intent 0 sensor signature and run ticks until completion
  SensorRaw intent0_raw = nominalSensors(30.0f, 7.6f);
  intent0_raw.ir_left = 0.85f;
  intent0_raw.ir_right = 0.10f;
  intent0_raw.aux = 0.05f;

  uint32_t seq = 4;
  for (uint32_t t = 1080; t <= 3500; t += 20) {
    if (t % 400 == 0) {
      char ping[128];
      std::snprintf(ping, sizeof(ping),
                    "{\"v\":1,\"seq\":%lu,\"src\":\"a1\",\"type\":\"ping\"}",
                    static_cast<unsigned long>(seq++));
      sendCmd(rebooted, ping, t);
    }
    rebooted.tick(t, intent0_raw);
    if (rebooted.sequenceStatus().completed) break;
  }

  TEST_ASSERT_EQUAL(0, rebooted.intent().class_id);
  TEST_ASSERT_TRUE(rebooted.sequenceStatus().completed);
  TEST_ASSERT_EQUAL(SystemState::ARMED, rebooted.state());
}

int main(int argc, char** argv) {
  (void)argc;
  (void)argv;
  UNITY_BEGIN();
  RUN_TEST(test_crc16_standard_vector);
  RUN_TEST(test_protocol_rejects_bad_crc_and_wrong_version);
  RUN_TEST(test_sensor_spike_rejection_and_battery_failsafe_hysteresis);
  RUN_TEST(test_authority_conflict_takeover_stale_seq_and_universal_estop);
  RUN_TEST(test_ping_does_not_sustain_stale_motion_and_link_loss_triggers_failsafe);
  RUN_TEST(test_tt_motor_reversal_deadtime_interlock);
  RUN_TEST(test_tracking_lock_bounded_adaptation_and_lost_target_stop);
  RUN_TEST(test_learning_persistence_and_sequential_execution);
  return UNITY_END();
}
