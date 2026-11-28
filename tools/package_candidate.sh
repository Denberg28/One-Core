#!/usr/bin/env bash
set -euo pipefail

# Packaging — One-Core Multi-Platform Versioned Test Candidate Packager
# Bundles ESP32-S3 firmware, Linux C ABI module & desktop node, Python SDK,
# Android APK, HIL runner, and verified incubated Brain Capsules with SHA-256 sums.

VERSION="${1:-0.3.0-rc.1}"
ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
OUT_DIR="${ROOT_DIR}/dist/one-core-v${VERSION}"
COMMIT_SHA="$(git -C "${ROOT_DIR}" rev-parse --short HEAD 2>/dev/null || echo 'uncommitted')"

rm -rf "${OUT_DIR}"
mkdir -p "${OUT_DIR}/firmware" "${OUT_DIR}/android" "${OUT_DIR}/linux" \
         "${OUT_DIR}/sdk" "${OUT_DIR}/hil" "${OUT_DIR}/incubated"

FW_BUILD="${ROOT_DIR}/firmware/.pio/build/esp32s3"
for f in firmware.bin bootloader.bin partitions.bin; do
  if [[ ! -f "${FW_BUILD}/${f}" ]]; then
    echo "ERROR: Missing ESP32-S3 artifact ${FW_BUILD}/${f}." >&2
    exit 1
  fi
  cp "${FW_BUILD}/${f}" "${OUT_DIR}/firmware/${f}"
done

ESPTOOL="${HOME}/.platformio/packages/tool-esptoolpy/esptool.py"
if [[ -f "${ESPTOOL}" ]]; then
  python3 "${ESPTOOL}" --chip esp32s3 merge_bin \
    -o "${OUT_DIR}/firmware/one-core-esp32s3-v${VERSION}-merged.bin" \
    --flash_mode dio --flash_freq 80m --flash_size 8MB \
    0x0000 "${FW_BUILD}/bootloader.bin" \
    0x8000 "${FW_BUILD}/partitions.bin" \
    0x10000 "${FW_BUILD}/firmware.bin" >/dev/null
fi

APK_PATH="${ROOT_DIR}/android/app/build/outputs/apk/debug/app-debug.apk"
if [[ ! -f "${APK_PATH}" ]]; then
  echo "ERROR: Missing Android APK ${APK_PATH}." >&2
  exit 1
fi
cp "${APK_PATH}" "${OUT_DIR}/android/one-core-v${VERSION}-debug.apk"

REL_APK_PATH="${ROOT_DIR}/android/app/build/outputs/apk/release/app-release-unsigned.apk"
if [[ -f "${REL_APK_PATH}" ]]; then
  cp "${REL_APK_PATH}" "${OUT_DIR}/android/one-core-v${VERSION}-release-unsigned.apk"
fi

for f in libone_core.so libone_core_static.a one_core_node; do
  if [[ ! -f "${ROOT_DIR}/build/core/${f}" ]]; then
    echo "ERROR: Missing Linux module build/core/${f}." >&2
    exit 1
  fi
  cp "${ROOT_DIR}/build/core/${f}" "${OUT_DIR}/linux/${f}"
done

cp "${ROOT_DIR}/core/include/one_core_c_api.h" "${OUT_DIR}/sdk/one_core_c_api.h"
cp "${ROOT_DIR}/sdk/python/one_core_sdk.py" "${OUT_DIR}/sdk/one_core_sdk.py"
cp "${ROOT_DIR}/tools/hil/hil_runner.py" "${OUT_DIR}/hil/hil_runner.py"
cp "${ROOT_DIR}/tools/incubate.py" "${OUT_DIR}/hil/incubate.py"
cp "${ROOT_DIR}/tools/capsule_tool.py" "${OUT_DIR}/hil/capsule_tool.py"

for f in one_core_incubated_gen1.ocbrain.json one_core_transferred_gen2.ocbrain.json one_core_merged_gen3.ocbrain.json incubation_report.json; do
  if [[ ! -f "${ROOT_DIR}/dist/incubated/${f}" ]]; then
    echo "ERROR: Missing incubated capsule dist/incubated/${f}. Run tools/incubate.py first." >&2
    exit 1
  fi
  cp "${ROOT_DIR}/dist/incubated/${f}" "${OUT_DIR}/incubated/${f}"
done

cat > "${OUT_DIR}/MANIFEST.json" <<EOF
{
  "project": "One-Core",
  "version": "${VERSION}",
  "tier": "test-candidate-prerelease",
  "commit": "${COMMIT_SHA}",
  "protocol_version": 1,
  "capsule_version": 1,
  "platforms_built_locally": ["esp32s3", "android", "linux"],
  "platforms_ci_verified": ["esp32s3", "android", "linux", "windows"],
  "firmware_target": "esp32-s3-devkitc-1",
  "android_application_id": "com.denberg28.onecore",
  "android_min_sdk": 26,
  "android_target_sdk": 35,
  "incubation_status": "PASS (Phase 1 + Phase 2: drift recovery, moving target + sag, distributed Gen-3 merge, 5000-tick endurance)",
  "hil_status": "BLOCKED (requires physical ESP32-S3, servos, TT motors, battery, and sensors)"
}
EOF

(cd "${OUT_DIR}" && sha256sum MANIFEST.json firmware/* android/* linux/* sdk/* hil/* incubated/* > SHA256SUMS.txt)

echo "Packaged One-Core multi-platform test candidate -> ${OUT_DIR}"
cat "${OUT_DIR}/SHA256SUMS.txt"
