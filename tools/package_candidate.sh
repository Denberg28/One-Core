#!/usr/bin/env bash
set -euo pipefail

# Packaging — One-Core Versioned Test Candidate Packager
# Ties firmware ESP32-S3 binaries, Android APK, and HIL validation suite to
# the exact git commit with SHA-256 checksums and a machine-readable manifest.

VERSION="${1:-0.1.0-rc.1}"
ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
OUT_DIR="${ROOT_DIR}/dist/one-core-v${VERSION}"
COMMIT_SHA="$(git -C "${ROOT_DIR}" rev-parse --short HEAD 2>/dev/null || echo 'uncommitted')"

rm -rf "${OUT_DIR}"
mkdir -p "${OUT_DIR}/firmware" "${OUT_DIR}/android" "${OUT_DIR}/hil"

FW_BUILD="${ROOT_DIR}/firmware/.pio/build/esp32s3"
for f in firmware.bin bootloader.bin partitions.bin; do
  if [[ ! -f "${FW_BUILD}/${f}" ]]; then
    echo "ERROR: Missing ESP32-S3 artifact ${FW_BUILD}/${f}. Run 'pio run -e esp32s3' first." >&2
    exit 1
  fi
  cp "${FW_BUILD}/${f}" "${OUT_DIR}/firmware/${f}"
done

APK_PATH="${ROOT_DIR}/android/app/build/outputs/apk/debug/app-debug.apk"
if [[ ! -f "${APK_PATH}" ]]; then
  echo "ERROR: Missing Android APK ${APK_PATH}. Run './gradlew assembleDebug' first." >&2
  exit 1
fi
cp "${APK_PATH}" "${OUT_DIR}/android/one-core-v${VERSION}-debug.apk"
cp "${ROOT_DIR}/tools/hil/hil_runner.py" "${OUT_DIR}/hil/hil_runner.py"

cat > "${OUT_DIR}/MANIFEST.json" <<EOF
{
  "project": "One-Core",
  "version": "${VERSION}",
  "tier": "test-candidate-prerelease",
  "commit": "${COMMIT_SHA}",
  "protocol_version": 1,
  "firmware_target": "esp32-s3-devkitc-1",
  "android_application_id": "com.denberg28.onecore",
  "android_min_sdk": 26,
  "android_target_sdk": 35,
  "hil_status": "BLOCKED (requires physical ESP32-S3, servos, TT motors, battery, and sensors)"
}
EOF

(cd "${OUT_DIR}" && sha256sum MANIFEST.json firmware/* android/* hil/* > SHA256SUMS.txt)

echo "Packaged One-Core test candidate -> ${OUT_DIR}"
cat "${OUT_DIR}/SHA256SUMS.txt"
