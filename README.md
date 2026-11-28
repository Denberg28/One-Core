# One-Core

**One-Core** is a free-first, local-only, **portable growing AI brain module** designed to transfer seamlessly across **ESP32-S3 ↔ Android ↔ Windows ↔ Linux**. One single zero-dependency C++17/C11 engine (`core/`) senses local inputs and battery health, learns user-taught intents online (Welford mean + variance + reinforcement feedback), tracks targets with bounded NLMS adaptation, executes ordered task sequences, and packages its learned state into checksum-verified **Brain Capsules (`.ocbrain.json`)** that transfer losslessly between platforms.

> **Current Status**: `v0.2.0-rc.1` (**Test Candidate / Prerelease — Initial Incubation Verified**). Portable `core/` (`libone_core.so` / `one_core.dll` / `esp32s3`), initial incubation (`SEED -> SPROUTING -> ADAPTING -> INCUBATED`, cross-system capsule transfer `gen 1 -> gen 2`), Gate D integration, and Android companion pass automated checks. Physical Hardware-in-the-Loop (**Gate E — HIL**) remains **BLOCKED** pending execution on physical ESP32-S3/actuators.

## Cross-Platform Transfer & Growth Architecture

```text
                ┌────────────────────────────────────────────────────┐
                │   core/ (Single Authoritative C++17 + C11 ABI)     │
                │  SensorFilter • Welford Learner • Alpha-Beta Track │
                │  SequenceEngine • SafetyController • Brain Capsule │
                └───────┬───────────────┬──────────────┬─────────────┘
                        │               │              │
         ┌──────────────▼───┐    ┌──────▼──────┐   ┌───▼───────────────┐
         │ ESP32-S3 Firmware│    │Linux/Windows│   │ Android Companion │
         │ (PlatformIO HAL) │◄──►│one_core_node│◄─►│(Kotlin + Compose) │
         │ Wi-Fi/USB + NVS  │    │.so/.dll+SDK │   │Local Capsule Sync │
         └──────────────────┘    └─────────────┘   └───────────────────┘
                ▲                                           ▲
                └──── Portable Brain Capsule (.ocbrain.json + CRC16) ──┘
```

## Repository Layout

| Path | Responsibility |
| --- | --- |
| [`core/`](core/) | Standalone portable C++17 brain + stable C11 ABI (`one_core_c_api.h`), single config (`core/include/one_core_config.h`), CMake + PlatformIO `library.json` |
| [`desktop/one_core_node.cpp`](desktop/one_core_node.cpp) | Cross-platform **Linux & Windows** TCP brain host + Brain Capsule CLI (`--capsule-in`, `--capsule-out`) |
| [`sdk/python/one_core_sdk.py`](sdk/python/one_core_sdk.py) | Zero-dependency Python `ctypes` wrapper loading `libone_core.so` (Linux) or `one_core.dll` (Windows) |
| [`firmware/`](firmware/) | ESP32-S3 HAL (LEDC 50 Hz servos, 1 kHz H-bridge TT motors, ADC/HC-SR04 sensors, NVS, SoftAP TCP + USB-CDC) consuming `core/` |
| [`android/`](android/) | Kotlin + Jetpack Compose Material 3 companion (`com.denberg28.onecore`) with growth telemetry, reinforcement feedback, and local Brain Capsule pull/push |
| [`tools/incubate.py`](tools/incubate.py) | Automated initial incubation (`SEED -> INCUBATED`) & cross-system Brain Capsule transfer verification |
| [`tools/hil/hil_runner.py`](tools/hil/hil_runner.py) | Runnable Python 3 Gate D (simulator) & Gate E (physical HIL) protocol/fault validation suite |
| [`tools/package_candidate.sh`](tools/package_candidate.sh) | Multi-platform versioned artifact packager with `MANIFEST.json` and `SHA256SUMS.txt` |

## Reproducible Build, Incubation & Test Commands

### 1. Build Portable Core Module & Desktop Node (Linux / Windows)
```bash
# Linux
cmake -S core -B build/core -DCMAKE_BUILD_TYPE=Release
cmake --build build/core --parallel
ctest --test-dir build/core --output-on-failure

# Windows (PowerShell / MSVC)
cmake -S core -B build/core
cmake --build build/core --config Release
ctest --test-dir build/core -C Release --output-on-failure
```

### 2. Run Initial Incubation & Cross-System Capsule Transfer (Linux or Windows)
```bash
python3 tools/incubate.py --out dist/incubated --port 4215
# Produces dist/incubated/{one_core_incubated_gen1.ocbrain.json, one_core_transferred_gen2.ocbrain.json, incubation_report.json}
```

### 3. Build & Test ESP32-S3 Firmware (`esp32-s3-devkitc-1`)
```bash
cd firmware
pio test -e native -v      # Gate B/C: Unity unit & safety regression suite
pio run -e esp32s3         # Gate A: compile ESP32-S3 firmware binaries
```

### 4. Gate D — Protocol & Fault Integration Suite
```bash
./build/core/one_core_node --port 4210 &
python3 tools/hil/hil_runner.py --host 127.0.0.1 --port 4210 --mode sim
```

### 5. Android Unit Tests, Lint & Debug APK
```bash
cd android
./gradlew testDebugUnitTest lintDebug assembleDebug --no-daemon
```

### 6. Package Multi-Platform Test Candidate
```bash
./tools/package_candidate.sh 0.2.0-rc.1
```

## Documentation & Governance

- Architecture, Brain Capsule v1 & Protocol v1: [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md)
- Manual-edit & tuning locator table: [`docs/CODE_EDIT_GUIDE.md`](docs/CODE_EDIT_GUIDE.md)
- QA gates, incubation evidence & HIL procedure: [`docs/TESTING.md`](docs/TESTING.md)
- Known issues & limitations: [`docs/KNOWN_ISSUES.md`](docs/KNOWN_ISSUES.md)
- Release notes & rollback: [`CHANGELOG.md`](CHANGELOG.md)
- Governance rules: [`AGENTS.md`](AGENTS.md)
