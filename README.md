# One-Core

**One-Core** is a free-first, local-only, lightweight adaptive AI brain for **ESP32-S3** with an **Android** companion app. It senses local sensors and battery voltage, learns and detects user-taught sensor/input intents on-device, tracks targets with bounded online adaptation, executes ordered multi-step task sequences, and commands servo and TT DC gear motors under deterministic safety watchdogs.

> **Current Status**: `v0.1.0-rc.1` (**Test Candidate / Prerelease**). Firmware (`native` + `esp32s3`), Android companion (`minSdk 26`, `targetSdk 35`), and Gate D simulator integration pass automated verification. Physical Hardware-in-the-Loop (**Gate E — HIL**) is **BLOCKED** pending execution on physical ESP32-S3, servo, TT-motor, battery, and sensor hardware. Do **not** treat as a stable release until HIL passes.

## Key Capabilities

- **Sense & Accuracy**: 5-point median spike rejection + EMA smoothing for ultrasonic range, dual IR proximity, aux analog input, and 2S Li-ion/LiPo battery voltage with sag compensation.
- **On-Device Learning & Adaptability**: 8-class nearest-centroid online intent classifier + bounded NLMS servo trim (`±10°`) and tracking gain (`0.65x–1.35x`) adaptation stored locally in ESP32 NVS.
- **Targeted Tracking**: 2-axis alpha-beta state estimator, critically-damped rate control, lock-hold confirmation, lost-target safe stop, and obstacle-aware TT approach (`<= 15 cm` forward stop).
- **Sequential Control**: Up to 16 ordered steps (`MOVE_SERVO`, `DRIVE_TT`, `TRACK_TARGET`, `WAIT_MS`, `WAIT_SENSOR_LT`, `WAIT_INTENT`) editable/stored locally on Android and executed deterministically on ESP32-S3.
- **Reliability & Physical Safety**: Single active authority, explicit `takeover`, universal `E-STOP`, separate motion (`500 ms`) and link (`1500 ms`) downstream watchdogs, 2S low-battery failsafe (`6.4 V` debounced, `6.6 V` recovery hysteresis), `120 ms` TT motor reversal dead-time interlock, and Android background auto-disarm.

## Repository Layout

| Path | Responsibility |
| --- | --- |
| `firmware/include/one_core_config.h` | Single authoritative hardware pins, limits, watchdogs, battery cutoffs, tracking/learning bounds |
| `firmware/lib/one_core/` | Pure portable C++17 AI brain compiled identically for `esp32s3`, `native` tests, and `one_core_sim` |
| `firmware/src/` | ESP32-S3 HAL (LEDC servos, H-bridge TT motors, ADC/HC-SR04 sensors, NVS, Wi-Fi SoftAP + USB-CDC) |
| `firmware/sim/one_core_sim.cpp` | Native Linux TCP simulator wrapping `OneCoreBrain` for Gate D integration testing |
| `android/` | Kotlin + Jetpack Compose Material 3 companion (`com.denberg28.onecore`, local JSON storage) |
| `tools/hil/hil_runner.py` | Runnable Python 3 Gate D (simulator) & Gate E (physical HIL) protocol/fault validation suite |
| `tools/package_candidate.sh` | Reproducible versioned artifact packager (`firmware.bin`, APK, HIL script, SHA-256 checksums) |
| `docs/` | `ARCHITECTURE.md`, `CODE_EDIT_GUIDE.md`, `TESTING.md`, `KNOWN_ISSUES.md` |

## Reproducible Setup, Build & Test Commands

### Prerequisites
- **Firmware**: Python 3.10+, `pip install platformio==6.2.0`, `g++` (C++17)
- **Android**: JDK 17+, Android SDK (`platforms;android-35`, `build-tools;35.0.0`)
- **HIL Runner**: Python 3.10+ (standard library only)

### 1. Firmware Unit Tests & ESP32-S3 Build
```bash
cd firmware
pio test -e native -v      # Gate B/C: C++17 brain unit & safety regression tests
pio run -e esp32s3         # Gate A: compile ESP32-S3 target firmware (.pio/build/esp32s3/*.bin)
```

### 2. Gate D — Native Simulator Integration & Fault Suite
```bash
g++ -std=gnu++17 -O2 -Wall -Wextra -Ifirmware/include -Ifirmware/lib/one_core \
  firmware/sim/one_core_sim.cpp firmware/lib/one_core/*.cpp -o firmware/sim/one_core_sim
./firmware/sim/one_core_sim --port 4210 &
python3 tools/hil/hil_runner.py --host 127.0.0.1 --port 4210 --mode sim
```

### 3. Android Unit Tests, Lint & Debug APK
```bash
cd android
./gradlew testDebugUnitTest lintDebug assembleDebug --no-daemon
```

### 4. Package Versioned Test Candidate
```bash
./tools/package_candidate.sh 0.1.0-rc.1
# Output: dist/one-core-v0.1.0-rc.1/ (firmware/*.bin, android/*.apk, hil/hil_runner.py, MANIFEST.json, SHA256SUMS.txt)
```

## Flashing & Installation (Bench / HIL)

1. **Flash ESP32-S3 (`esp32-s3-devkitc-1`)**:
   ```bash
   cd firmware && pio run -e esp32s3 -t upload
   ```
   Or flash packaged binaries with `esptool.py`:
   ```bash
   esptool.py --chip esp32s3 --baud 460800 write_flash -z \
     0x0000 bootloader.bin 0x8000 partitions.bin 0x10000 firmware.bin
   ```
2. **Install Android Companion**:
   ```bash
   adb install -r dist/one-core-v0.1.0-rc.1/android/one-core-v0.1.0-rc.1-debug.apk
   ```
3. **Connect**: Join ESP32-S3 SoftAP `OneCore-Brain` (default local bench password `onecore1234`), open **One-Core**, connect to `192.168.4.1:4210`, verify telemetry in `IDLE_SAFE`, and run the restrained HIL procedure in [`docs/TESTING.md`](docs/TESTING.md) before loaded motion.

## Documentation & Governance

- Architecture, pin map & Protocol v1: [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md)
- Manual-edit & tuning locator table: [`docs/CODE_EDIT_GUIDE.md`](docs/CODE_EDIT_GUIDE.md)
- QA gates, regression suite & HIL procedure: [`docs/TESTING.md`](docs/TESTING.md)
- Known issues & limitations: [`docs/KNOWN_ISSUES.md`](docs/KNOWN_ISSUES.md)
- Release notes & rollback: [`CHANGELOG.md`](CHANGELOG.md)
- Engineering governance: [`AGENTS.md`](AGENTS.md)
