#pragma once

#include <cstddef>
#include <cstdint>
#include "one_core_types.h"

/* ============================================================================
   Portability — Cross-System Brain Capsule Codec (core/include/capsule.h)
   Serializes & verifies architecture-independent Brain Capsules (.ocbrain.json)
   so learned intents, Welford variances, NLMS trims, growth lineage, and
   sequences transfer losslessly across ESP32-S3, Android, Windows, and Linux.
   Format: <json_capsule_object>*<4_HEX_CRC16>\n (zero heap allocation).
   ============================================================================ */

namespace onecore {

size_t encodeBrainCapsule(const PersistedBrainState& state, char* out,
                          size_t out_cap);

bool decodeBrainCapsule(const char* capsule, size_t len,
                        PersistedBrainState& out_state);

}  // namespace onecore
