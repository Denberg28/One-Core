#pragma once

#include "one_core_brain.h"

/* ============================================================================
   ESP32-S3 HAL — Local NVS Persistence (hal_storage.h)
   Stores CRC-checked PersistedBrainState locally in ESP32 NVS flash.
   ============================================================================ */

namespace onecore {

class HalStorage : public PersistenceBackend {
 public:
  bool begin();
  bool save(const PersistedBrainState& state) override;
  bool load(PersistedBrainState& out_state) override;

 private:
  bool ready_ = false;
};

}  // namespace onecore
