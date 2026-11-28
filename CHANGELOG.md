# Changelog

All notable changes to **One-Core** are documented here.
Versioning follows Semantic Versioning (`vX.Y.Z` for HIL-validated stable releases; `vX.Y.Z-rc.N` for test candidates).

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
