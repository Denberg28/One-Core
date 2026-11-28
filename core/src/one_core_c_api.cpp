#include "one_core_c_api.h"

#include "one_core_brain.h"
#include "one_core_config.h"
#include "protocol.h"

struct OneCoreHandle {
  onecore::OneCoreBrain brain;
};

extern "C" {

const char* onecore_version(void) { return onecore::FW_VERSION; }

const char* onecore_platform(void) { return onecore::PLATFORM_NAME; }

uint16_t onecore_crc16(const uint8_t* data, size_t len) {
  if (!data && len > 0) return 0;
  return onecore::crc16Ccitt(data, len);
}

OneCoreHandle* onecore_create(uint32_t now_ms) {
  auto* h = new OneCoreHandle();
  h->brain.init(now_ms, nullptr);
  return h;
}

void onecore_destroy(OneCoreHandle* handle) { delete handle; }

size_t onecore_handle_frame(OneCoreHandle* handle, const char* frame,
                            size_t frame_len, uint32_t now_ms, char* resp_buf,
                            size_t resp_cap) {
  if (!handle || !frame || !resp_buf || resp_cap == 0) return 0;
  return handle->brain.handleFrame(frame, frame_len, now_ms, resp_buf, resp_cap);
}

void onecore_tick(OneCoreHandle* handle, uint32_t now_ms,
                  const OneCoreSensorInput* sensors,
                  OneCoreActuatorState* out_actuators) {
  if (!handle) return;
  onecore::SensorRaw raw;
  if (sensors) {
    raw.distance_cm = sensors->distance_cm;
    raw.ir_left = sensors->ir_left;
    raw.ir_right = sensors->ir_right;
    raw.aux = sensors->aux;
    raw.battery_v = sensors->battery_v;
    raw.distance_valid = (sensors->distance_valid != 0);
  }
  const onecore::ActuatorOutput out = handle->brain.tick(now_ms, raw);
  if (out_actuators) {
    out_actuators->pan_deg = out.pan_deg;
    out_actuators->tilt_deg = out.tilt_deg;
    out_actuators->servos_enabled = out.servos_enabled ? 1 : 0;
    out_actuators->tt_left = out.tt_left;
    out_actuators->tt_right = out.tt_right;
    out_actuators->motors_enabled = out.motors_enabled ? 1 : 0;
  }
}

int onecore_get_growth(const OneCoreHandle* handle,
                       OneCoreGrowthView* out_view) {
  if (!handle || !out_view) return 0;
  const onecore::GrowthMetrics g = handle->brain.growth();
  const onecore::AdaptiveParams& a = handle->brain.adaptive();
  const onecore::IntentPrediction& p = handle->brain.intent();

  out_view->generation = g.generation;
  out_view->stage = static_cast<uint8_t>(g.stage);
  out_view->active_classes = g.active_classes;
  out_view->experience_samples = g.experience_samples;
  out_view->feedback_total = g.feedback_total;
  out_view->feedback_positive = g.feedback_positive;
  out_view->intent_accuracy = g.intent_accuracy;
  out_view->tracking_locks = g.tracking_locks;
  out_view->pan_trim_deg = a.pan_trim_deg;
  out_view->tilt_trim_deg = a.tilt_trim_deg;
  out_view->gain_scale = a.gain_scale;
  out_view->predicted_class = p.class_id;
  out_view->predicted_conf = p.confidence;
  out_view->safety_bounds_ok = g.safety_bounds_ok ? 1 : 0;
  return 1;
}

size_t onecore_export_capsule(const OneCoreHandle* handle, char* out_buf,
                              size_t out_cap) {
  if (!handle || !out_buf || out_cap == 0) return 0;
  return handle->brain.exportCapsule(out_buf, out_cap);
}

int onecore_import_capsule(OneCoreHandle* handle, const char* capsule_str,
                           size_t capsule_len, uint32_t now_ms) {
  if (!handle || !capsule_str || capsule_len == 0) return 0;
  return handle->brain.importCapsule(capsule_str, capsule_len, now_ms) ? 1 : 0;
}

int onecore_merge_capsule(OneCoreHandle* handle, const char* capsule_str,
                          size_t capsule_len, uint32_t now_ms) {
  if (!handle || !capsule_str || capsule_len == 0) return 0;
  return handle->brain.mergeCapsule(capsule_str, capsule_len, now_ms) ? 1 : 0;
}

}  // extern "C"
