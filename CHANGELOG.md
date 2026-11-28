# Changelog

All notable changes to **One-Core** are documented here.
Versioning follows Semantic Versioning (`vX.Y.Z` for HIL-validated stable releases; `vX.Y.Z-rc.N` for test candidates).

## [0.3.0-rc.1] — 2026-11-28 (Test Candidate — Phase 2 Multi-Generation Incubation & Distributed Merge)

### Added
- **Distributed Brain Capsule Merge (`merge_capsule`, `onecore_merge_capsule`)**:
  - Sample-weighted Welford centroid + pooled variance merging in `core/src/adaptive_learner.cpp` (`AdaptiveLearner::mergeFrom`) and `core/src/one_core_brain.cpp` (`OneCoreBrain::mergeCapsule`), allowing brains trained independently across ESP32-S3, Android, Windows, and Linux to combine skills safely in `IDLE_SAFE` with generation lineage tracking.
- **Online Drift-Tracking Reinforcement (`reinforceWithFeatures`)**:
  - Confirmed `learn_feedback` updates gently pull active intent centroids toward live shifted sensor environments (`alpha = 0.18`) while keeping variance strictly bounded.
- **Cross-Platform Brain Capsule CLI (`tools/capsule_tool.py`)**:
  - Zero-dependency Linux/Windows CLI supporting `inspect`, `diff`, `merge`, `push [--merge]`, and `pull` over Protocol v1 TCP.
- **Phase 2 Incubation Campaign (`tools/incubate.py` Phases 5–7)**:
  - Verifies moving sinusoidal target tracking under 2S battery sag (`8.2 V -> 6.85 V`), `+0.12` ambient IR drift recovery via online reinforcement, distributed multi-brain Gen-3 merge (`4/4` classes), and 5,000-tick (`100 s @ 50 Hz`) endurance stability.
- **Android Companion (`versionCode 3`, `0.3.0-rc.1`)**:
  - Added non-destructive **Merge** vs. **Replace** Brain Capsule transfer actions in `LearnTab.kt` and `ProtocolCodec.kt`.
- **Persistent Session Checkpoint (`docs/STATUS.md`)**:
  - Compact continuity checkpoint for multi-session incubation handoff per `AGENTS.md` §2.3.

### Rollback
- Roll back to `v0.2.0-rc.1` (commit `1a39a2b` on `feat/one-core-portable-incubation-v0.2`) or `v0.1.0-rc.1` (`8c88af4`). Protocol v1 and Brain Capsule `cv=1` remain fully backward-compatible.

## [0.2.0-rc.1] — 2026-11-28 (Test Candidate — Portable Core & Initial Incubation)

### Added
- **Standalone Portable Core Module (`core/`)**:
  - Extracted pure C++17 brain into `core/` with `core/library.json` (PlatformIO) and `core/CMakeLists.txt` (Linux `.so`/`.a` + Windows `.dll`/`.lib`) — single source of truth shared across ESP32-S3, Android, Windows, and Linux.
  - Stable C11 ABI (`core/include/one_core_c_api.h`) enabling zero-duplication embedding from C, C++, Python `ctypes`, Rust, C#/.NET, and Android JNI.
  - **Welford Online Mean + Variance Learning**: `AdaptiveLearner` now learns per-sensor variance and uses dimension-normalized RMS Mahalanobis scoring plus `learn_feedback` (`+1` confirm / `-1` correction) reinforcement.
  - **Measurable Incubation Stage Engine**: Deterministic growth promotion (`SEED -> SPROUTING -> ADAPTING -> INCUBATED`) tracking generation lineage, experience samples, verified intent accuracy, tracking locks, and safety-bound compliance.
  - **Portable Brain Capsules (`core/src/capsule.cpp`, `.ocbrain.json`)**: Architecture-independent JSON + `CRC-16/CCITT-FALSE` transfer format (`export_capsule` / `import_capsule`) that transfers intents, variances, NLMS trims, growth metrics, and sequences losslessly across platforms while enforcing `IDLE_SAFE` on import.
- **Cross-Platform Desktop Host & Python SDK**:
  - `desktop/one_core_node.cpp`: Portable Linux (POSIX) & Windows (Winsock2) TCP host node with `--capsule-in` / `--capsule-out`.
  - `sdk/python/one_core_sdk.py`: Zero-dependency Python `ctypes` SDK for Linux `.so` and Windows `.dll`.
  - `tools/incubate.py`: Automated initial incubation & live cross-system transfer verification harness.
- **Android Companion Upgrades (`versionCode 2`, `0.2.0-rc.1`)**:
  - Added live incubation stage/generation/platform telemetry, `Confirm Intent` / `Mark Incorrect` reinforcement controls, and local `.ocbrain.json` `Pull Capsule` / `Transfer to Brain` actions in `LearnTab.kt`.
- **4-Platform CI Matrix (`.github/workflows/ci.yml`)**:
  - Added Linux CMake + Incubation job and `windows-latest` MSVC DLL + Incubation job alongside ESP32-S3 firmware and Android CI.

### Changed
- Removed duplicated `firmware/lib/one_core/`, `firmware/include/one_core_config.h`, and Linux-only `firmware/sim/one_core_sim.cpp` after migrating all callers to `core/` and `desktop/one_core_node.cpp`.

### Rollback
- Roll back to `v0.1.0-rc.1` (commit `8c88af4` on `feat/one-core-v0.1.0-rc.1`) if needed. Protocol v1 remains wire-compatible; erase ESP32 NVS (`esptool.py erase_flash`) when downgrading persisted NVS schema v2 -> v1.

## [0.1.0-rc.1] — 2026-11-28 (Test Candidate / Prerelease)

### Added
- **ESP32-S3 Lightweight AI Brain (`firmware/`)**:
  - Portable C++17 core (`firmware/lib/one_core/`) decoupled from hardware HAL.
  - `SensorFilter`: 5-point median spike rejection, EMA smoothing, normalized 4D ML features, debounced 2S battery warning/cutoff with hysteresis, and motor voltage-sag compensation.
  - `AdaptiveLearner`: On-device 8-class nearest-centroid intent classifier with incremental EMA updates + bounded NLMS servo trim (`±10°`) and tracking gain (`0.65x–1.35x`) adaptation.
  - `TargetTracker`: 2-axis alpha-beta estimator, critically-damped rate control, lock-hold detector, target-lost safe stop, and obstacle-safe TT motor approach.
  - `SequenceEngine`: Deterministic ordered multi-step task runner (`MOVE_SERVO`, `DRIVE_TT`, `TRACK_TARGET`, `WAIT_MS`, `WAIT_SENSOR_LT`, `WAIT_INTENT`) with per-step timeouts and instant fault abort.
  - `SafetyController`: Single active authority, explicit `takeover`, universal `estop`, separate motion (`500 ms`) and link (`1500 ms`) watchdogs, servo slew/bounds, and TT motor `120 ms` reversal dead-time interlock.
  - `Protocol v1`: Zero-allocation NDJSON + `CRC-16/CCITT-FALSE` framing over Wi-Fi SoftAP TCP (`4210`) and USB-CDC Serial (`115200`).
  - ESP32-S3 HAL (`firmware/src/`): LEDC 50 Hz servos, 1 kHz H-bridge TT motors, ADC battery/IR/aux sensors, bounded HC-SR04 ultrasonic reader, local NVS persistence (`Preferences`), and 3 s hardware task watchdog.
  - Native Linux TCP simulator (`firmware/sim/one_core_sim.cpp`) wrapping the exact `OneCoreBrain` C++ engine.
- **Android Companion App (`android/`)**:
  - Kotlin + Jetpack Compose Material 3 app (`com.denberg28.onecore`, minSdk 26, targetSdk 35).
  - Persistent high-contrast `E-STOP`, live state/battery header, Direct/Track control tab, Sequence builder/runner tab, On-device Learn/NVS tab, local-only JSON persistence (`LocalStore`), and automatic safe disarm on backgrounding / throttle zeroing on tab switch.
- **Verification, HIL & CI (`tools/`, `.github/workflows/ci.yml`, `docs/`)**:
  - Native Unity unit/regression test suite (`firmware/test/test_one_core/`).
  - Android JVM unit tests (`ProtocolCodecTest`, `LocalStoreTest`, `ControlSafetyPolicyTest`).
  - Runnable Python 3 simulator/HIL runner (`tools/hil/hil_runner.py`) and versioned packager (`tools/package_candidate.sh`).

### Known Limitations
- **Gate E (HIL) is BLOCKED** (no physical ESP32-S3/actuators attached to CI/build VM). Do not promote to stable `v0.1.0` until physical HIL passes.

### Rollback
- Initial test candidate baseline; no prior release exists. To restore factory firmware state on an ESP32-S3, send `learn_reset` (`all=1`) + `save_profile`, or erase NVS (`esptool.py erase_flash`) and re-flash a verified artifact bundle.
