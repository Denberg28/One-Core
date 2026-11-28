#pragma once

#include <stddef.h>
#include <stdint.h>

/* ============================================================================
   One-Core Stable C11 ABI (core/include/one_core_c_api.h)
   Cross-platform embedding boundary for Linux (.so), Windows (.dll),
   Android (JNI), Python (ctypes), Rust, and C#.
   ============================================================================ */

#if defined(_WIN32) && !defined(ONECORE_STATIC)
#  if defined(ONECORE_BUILDING_DLL)
#    define ONECORE_API __declspec(dllexport)
#  else
#    define ONECORE_API __declspec(dllimport)
#  endif
#elif defined(__GNUC__) || defined(__clang__)
#  define ONECORE_API __attribute__((visibility("default")))
#else
#  define ONECORE_API
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef struct OneCoreHandle OneCoreHandle;

typedef struct OneCoreSensorInput {
  float distance_cm;
  float ir_left;
  float ir_right;
  float aux;
  float battery_v;
  uint8_t distance_valid;
} OneCoreSensorInput;

typedef struct OneCoreActuatorState {
  float pan_deg;
  float tilt_deg;
  uint8_t servos_enabled;
  float tt_left;
  float tt_right;
  uint8_t motors_enabled;
} OneCoreActuatorState;

typedef struct OneCoreGrowthView {
  uint16_t generation;
  uint8_t stage;              // 0=SEED, 1=SPROUTING, 2=ADAPTING, 3=INCUBATED
  uint8_t active_classes;
  uint32_t experience_samples;
  uint32_t feedback_total;
  uint32_t feedback_positive;
  float intent_accuracy;
  uint32_t tracking_locks;
  float pan_trim_deg;
  float tilt_trim_deg;
  float gain_scale;
  int8_t predicted_class;
  float predicted_conf;
  uint8_t safety_bounds_ok;
} OneCoreGrowthView;

ONECORE_API const char* onecore_version(void);
ONECORE_API const char* onecore_platform(void);
ONECORE_API uint16_t onecore_crc16(const uint8_t* data, size_t len);

ONECORE_API OneCoreHandle* onecore_create(uint32_t now_ms);
ONECORE_API void onecore_destroy(OneCoreHandle* handle);

ONECORE_API size_t onecore_handle_frame(OneCoreHandle* handle,
                                        const char* frame, size_t frame_len,
                                        uint32_t now_ms, char* resp_buf,
                                        size_t resp_cap);

ONECORE_API void onecore_tick(OneCoreHandle* handle, uint32_t now_ms,
                              const OneCoreSensorInput* sensors,
                              OneCoreActuatorState* out_actuators);

ONECORE_API int onecore_get_growth(const OneCoreHandle* handle,
                                   OneCoreGrowthView* out_view);

/* Portable Brain Capsule Transfer — Architecture-independent JSON + CRC16 */
ONECORE_API size_t onecore_export_capsule(const OneCoreHandle* handle,
                                          char* out_buf, size_t out_cap);

ONECORE_API int onecore_import_capsule(OneCoreHandle* handle,
                                       const char* capsule_str,
                                       size_t capsule_len, uint32_t now_ms);

ONECORE_API int onecore_merge_capsule(OneCoreHandle* handle,
                                      const char* capsule_str,
                                      size_t capsule_len, uint32_t now_ms);

#ifdef __cplusplus
}
#endif
