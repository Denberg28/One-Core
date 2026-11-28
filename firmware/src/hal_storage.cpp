#include "hal_storage.h"

#include <Preferences.h>

namespace onecore {

namespace {
constexpr const char* kNvsNamespace = "onecore";
constexpr const char* kNvsBlobKey = "brain_v1";
}  // namespace

bool HalStorage::begin() {
  ready_ = true;
  return true;
}

bool HalStorage::save(const PersistedBrainState& state) {
  if (!ready_) return false;
  Preferences prefs;
  if (!prefs.begin(kNvsNamespace, false)) return false;
  const size_t written = prefs.putBytes(kNvsBlobKey, &state, sizeof(state));
  prefs.end();
  return written == sizeof(state);
}

bool HalStorage::load(PersistedBrainState& out_state) {
  if (!ready_) return false;
  Preferences prefs;
  if (!prefs.begin(kNvsNamespace, true)) return false;
  const size_t len = prefs.getBytesLength(kNvsBlobKey);
  bool ok = false;
  if (len == sizeof(out_state)) {
    ok = (prefs.getBytes(kNvsBlobKey, &out_state, sizeof(out_state)) ==
          sizeof(out_state));
  }
  prefs.end();
  return ok;
}

}  // namespace onecore
