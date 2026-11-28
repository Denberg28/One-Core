#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

#include "one_core_c_api.h"
#include "one_core_config.h"
#include "protocol.h"

/* ============================================================================
   Portable Core CTest Suite (core/tests/test_core_portable.cpp)
   Runs identically on Linux and Windows to verify the stable C11 ABI,
   Welford variance-weighted learning, incubation stage promotion, and
   lossless Brain Capsule transfer + corrupt-capsule rejection.
   ============================================================================ */

namespace {

std::string signJson(const std::string& json) {
  char buf[onecore::MAX_FRAME_LEN + 16];
  std::memcpy(buf, json.data(), json.size());
  const size_t n = onecore::appendCrcAndNewline(buf, json.size(), sizeof(buf));
  assert(n > 0);
  return std::string(buf, n);
}

std::string callFrame(OneCoreHandle* h, const std::string& json, uint32_t now_ms) {
  const std::string frame = signJson(json);
  char resp[onecore::MAX_FRAME_LEN + 16] = {0};
  const size_t r = onecore_handle_frame(h, frame.c_str(), frame.size(), now_ms,
                                        resp, sizeof(resp));
  return std::string(resp, r);
}

OneCoreSensorInput makeSensors(float dist, float il, float ir, float aux) {
  OneCoreSensorInput s{};
  s.distance_cm = dist;
  s.ir_left = il;
  s.ir_right = ir;
  s.aux = aux;
  s.battery_v = 7.6f;
  s.distance_valid = 1;
  return s;
}

}  // namespace

int main() {
  // 1. CRC-16 check vector via C ABI
  const char* vec = "123456789";
  assert(onecore_crc16(reinterpret_cast<const uint8_t*>(vec), 9) == 0x29B1);

  OneCoreHandle* brainA = onecore_create(0);
  assert(brainA != nullptr);

  OneCoreGrowthView gv{};
  assert(onecore_get_growth(brainA, &gv) == 1);
  assert(gv.stage == 0);  // SEED
  assert(gv.generation == 1);

  // 2. Teach 2 classes with varying noise on aux (Welford learns aux has high variance)
  callFrame(brainA, R"({"v":1,"seq":1,"src":"capi","type":"hello"})", 10);
  uint32_t seq = 2;
  uint32_t t = 20;
  for (int i = 0; i < 12; ++i) {
    const float noisy_aux = (i % 2 == 0) ? 0.05f : 0.90f;
    char cmd[220];
    std::snprintf(cmd, sizeof(cmd),
                  "{\"v\":1,\"seq\":%u,\"src\":\"capi\",\"type\":\"learn_sample\","
                  "\"cls\":0,\"use_live\":0,\"f0\":0.15,\"f1\":0.88,\"f2\":0.10,"
                  "\"f3\":%.2f,\"pan\":125,\"tilt\":85,\"tt\":0.2}",
                  seq++, noisy_aux);
    assert(callFrame(brainA, cmd, t).find("\"ack\"") != std::string::npos);
    t += 20;

    std::snprintf(cmd, sizeof(cmd),
                  "{\"v\":1,\"seq\":%u,\"src\":\"capi\",\"type\":\"learn_sample\","
                  "\"cls\":1,\"use_live\":0,\"f0\":0.75,\"f1\":0.10,\"f2\":0.88,"
                  "\"f3\":%.2f,\"pan\":55,\"tilt\":95,\"tt\":-0.2}",
                  seq++, noisy_aux);
    assert(callFrame(brainA, cmd, t).find("\"ack\"") != std::string::npos);
    t += 20;
  }

  // Reinforce accuracy
  for (int i = 0; i < 16; ++i) {
    char fb[140];
    std::snprintf(fb, sizeof(fb),
                  "{\"v\":1,\"seq\":%u,\"src\":\"capi\",\"type\":\"learn_feedback\","
                  "\"cls\":%d,\"ok\":1}",
                  seq++, i % 2);
    assert(callFrame(brainA, fb, t).find("\"ack\"") != std::string::npos);
    t += 20;
  }

  // Upload sequence & achieve a tracking lock so stage promotes to INCUBATED
  assert(callFrame(brainA,
                   "{\"v\":1,\"seq\":" + std::to_string(seq++) +
                       ",\"src\":\"capi\",\"type\":\"seq_upload\",\"steps\":\"1,110,88,2000;4,100,0,500\"}",
                   t)
             .find("\"ack\"") != std::string::npos);
  t += 20;
  callFrame(brainA, "{\"v\":1,\"seq\":" + std::to_string(seq++) + ",\"src\":\"capi\",\"type\":\"arm\"}", t);
  t += 20;
  callFrame(brainA, "{\"v\":1,\"seq\":" + std::to_string(seq++) + ",\"src\":\"capi\",\"type\":\"mode\",\"mode\":\"track\"}", t);

  OneCoreActuatorState act{};
  act.pan_deg = 90.0f;
  act.tilt_deg = 90.0f;
  for (int i = 0; i < 80; ++i) {
    t += 20;
    const float ex = (105.0f - act.pan_deg) / 60.0f;
    const float ey = (85.0f - act.tilt_deg) / 60.0f;
    char tcmd[180];
    std::snprintf(tcmd, sizeof(tcmd),
                  "{\"v\":1,\"seq\":%u,\"src\":\"capi\",\"type\":\"target\","
                  "\"x\":%.4f,\"y\":%.4f,\"dist\":45.0,\"conf\":0.95,\"approach\":0}",
                  seq++, ex, ey);
    callFrame(brainA, tcmd, t);
    auto s = makeSensors(30.0f, 0.88f, 0.10f, 0.50f);
    onecore_tick(brainA, t, &s, &act);
  }

  assert(onecore_get_growth(brainA, &gv) == 1);
  assert(gv.stage == 3);  // INCUBATED
  assert(gv.active_classes == 2);
  assert(gv.tracking_locks >= 1);
  assert(gv.intent_accuracy >= 0.95f);
  assert(gv.safety_bounds_ok == 1);

  // 3. Export Brain Capsule from Brain A & transfer to fresh Brain B
  char capsule[onecore::MAX_FRAME_LEN] = {0};
  const size_t cap_len = onecore_export_capsule(brainA, capsule, sizeof(capsule));
  assert(cap_len > 40);

  OneCoreHandle* brainB = onecore_create(5000);
  assert(onecore_import_capsule(brainB, capsule, cap_len, 5020) == 1);

  // Verify corrupt capsule is rejected without disturbing Brain B
  std::string bad_cap(capsule, cap_len);
  bad_cap[bad_cap.size() - 2] = (bad_cap[bad_cap.size() - 2] == '0') ? '1' : '0';
  assert(onecore_import_capsule(brainB, bad_cap.c_str(), bad_cap.size(), 5040) == 0);

  // Verify Brain B retains INCUBATED maturity, incremented generation, and accurate classification
  auto probe0 = makeSensors(30.0f, 0.88f, 0.10f, 0.70f);
  for (uint32_t k = 0; k < 6; ++k) {
    onecore_tick(brainB, 5060 + k * 20, &probe0, &act);
  }
  OneCoreGrowthView gvB{};
  assert(onecore_get_growth(brainB, &gvB) == 1);
  assert(gvB.generation == 2);
  assert(gvB.stage == 3);  // INCUBATED immediately after transfer!
  assert(gvB.predicted_class == 0);
  assert(gvB.predicted_conf >= 0.65f);
  assert(act.motors_enabled == 0);  // Safety invariant: never auto-arms on capsule import

  // 4. Distributed Brain Capsule Merge: Brain C teaches class 2, merges into Brain B -> 3 classes, gen 3
  OneCoreHandle* brainC = onecore_create(6000);
  callFrame(brainC, R"({"v":1,"seq":1,"src":"capi","type":"hello"})", 6010);
  callFrame(brainC,
            R"({"v":1,"seq":2,"src":"capi","type":"learn_sample","cls":2,"use_live":0,"f0":0.09,"f1":0.90,"f2":0.90,"f3":0.50,"pan":90,"tilt":75,"tt":0.0})",
            6020);
  char capC[onecore::MAX_FRAME_LEN] = {0};
  const size_t capC_len = onecore_export_capsule(brainC, capC, sizeof(capC));
  assert(capC_len > 40);
  assert(onecore_merge_capsule(brainB, capC, capC_len, 6040) == 1);

  OneCoreGrowthView gvMerged{};
  assert(onecore_get_growth(brainB, &gvMerged) == 1);
  assert(gvMerged.active_classes == 3);
  assert(gvMerged.generation == 3);
  assert(gvMerged.safety_bounds_ok == 1);

  onecore_destroy(brainA);
  onecore_destroy(brainB);
  onecore_destroy(brainC);
  std::printf("[PASS] test_core_portable (platform=%s, capsule_bytes=%zu, gen=1->2->%u, merged_classes=%u)\n",
              onecore_platform(), cap_len, static_cast<unsigned>(gvMerged.generation),
              static_cast<unsigned>(gvMerged.active_classes));
  return 0;
}
