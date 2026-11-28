# One-Core Testing, QA Gates & HIL Validation

This document defines the required QA gates (A–F), regression coverage, executable Hardware-in-the-Loop (HIL) procedure, and recorded verification evidence for **One-Core**.

## 1. QA Gate Summary (`v0.1.0-rc.1`)

| Gate | Scope | Status | Evidence Label | Notes |
| --- | --- | --- | --- | --- |
| A — Source/build | ESP32-S3 (`esp32s3`), `native`, `one_core_sim`, Android APK, lint, secret scan | PASS | build verified, reviewed | Zero compiler warnings (`-Wall -Wextra`); Android lint clean |
| B — Behavior | Filtering, battery debounce, tracking lock, online learning, sequencing, recovery | PASS | simulator tested | Firmware Unity `8/8` + Android JVM unit tests |
| C — Regression | Authority conflict/takeover, stale seq, ping vs. motion watchdog, reversal interlock, lifecycle disarm | PASS | simulator tested | Covered in `test_main.cpp`, `ControlSafetyPolicyTest`, `LocalStoreTest` |
| D — Integration | End-to-end TCP NDJSON*CRC16 against compiled C++17 `one_core_sim` | PASS | simulator tested | `tools/hil/hil_runner.py --mode sim`: `8/8` passed |
| E — HIL | Real signal path: Android/HIL -> Wi-Fi/USB -> ESP32-S3 -> LEDC/H-bridge -> Servos/TT/Battery/Sensors | **BLOCKED** | N/A (hardware absent) | Physical ESP32-S3 and actuators unavailable in VM; executable procedure below |
| F — Delivery | Versioned test candidate bundle, SHA-256 checksums, manifest, changelog, rollback | PASS | build verified | Packaged via `tools/package_candidate.sh 0.1.0-rc.1` (prerelease tier only) |

## 2. Exact Verification Commands

### Firmware Native Unit & Regression Suite (Gates A, B, C)
```bash
cd firmware
pio test -e native -v
```
Expected: `8 Tests 0 Failures 0 Ignored`, covering:
1. `test_crc16_standard_vector` (`"123456789" -> 0x29B1`)
2. `test_protocol_rejects_bad_crc_and_wrong_version`
3. `test_sensor_spike_rejection_and_battery_failsafe_hysteresis`
4. `test_authority_conflict_takeover_stale_seq_and_universal_estop`
5. `test_ping_does_not_sustain_stale_motion_and_link_loss_triggers_failsafe`
6. `test_tt_motor_reversal_deadtime_interlock`
7. `test_tracking_lock_bounded_adaptation_and_lost_target_stop`
8. `test_learning_persistence_and_sequential_execution`

### ESP32-S3 Hardware Firmware Build (Gate A)
```bash
cd firmware
pio run -e esp32s3
```
Expected: `SUCCESS`; emits `.pio/build/esp32s3/{bootloader.bin,partitions.bin,firmware.bin}`.

### Native Firmware Simulator Integration Suite (Gate D)
```bash
g++ -std=gnu++17 -O2 -Wall -Wextra -Ifirmware/include -Ifirmware/lib/one_core \
  firmware/sim/one_core_sim.cpp firmware/lib/one_core/*.cpp -o firmware/sim/one_core_sim
./firmware/sim/one_core_sim --port 4210 --state /tmp/one_core_gate_d.bin &
SIM_PID=$!
sleep 0.5
python3 tools/hil/hil_runner.py --host 127.0.0.1 --port 4210 --mode sim
kill $SIM_PID
```
Expected: `Summary (SIM): 8/8 passed`.

### Android Unit Tests, Lint & Debug APK (Gates A, B, C)
```bash
cd android
./gradlew testDebugUnitTest lintDebug assembleDebug --no-daemon
```
Expected: All JUnit tests pass (`ProtocolCodecTest`, `LocalStoreTest`, `ControlSafetyPolicyTest`), lint exits 0, and `app/build/outputs/apk/debug/app-debug.apk` builds cleanly.

### Candidate Packaging (Gate F)
```bash
./tools/package_candidate.sh 0.1.0-rc.1
```
Expected: Creates `dist/one-core-v0.1.0-rc.1/` with `MANIFEST.json`, `SHA256SUMS.txt`, ESP32-S3 binaries, Android APK, and `hil_runner.py`.

## 3. Executable Hardware-in-the-Loop (Gate E — HIL) Procedure

> **Safety Pre-Check**: Elevate chassis so TT wheels spin freely with zero load, remove high-torque servo arms during Stage 1, keep a physical battery disconnect switch within reach, and verify `GPIO 10` (HC-SR04 Echo) uses a 5 V -> 3.3 V resistor divider before powering on.

### Signal Path Under Test
`Android Companion / Python HIL Runner -> Wi-Fi SoftAP (192.168.4.1:4210) or USB-CDC (115200) -> ESP32-S3-DevKitC-1 -> LEDC 50 Hz Servo PWM / 1 kHz H-Bridge (L298N or TB6612FNG) -> Servos & TT Motors + 2S Li-ion Battery ADC + Ultrasonic/IR Sensors`

### Stage 1 — Unloaded Power-On & Boot Safety
1. Flash `v0.1.0-rc.1` binaries (`pio run -e esp32s3 -t upload`).
2. Measure voltage on `PIN_TT_LEFT_PWM` (GPIO 6), `PIN_TT_RIGHT_PWM` (GPIO 16), `PIN_TT_*_IN1/IN2`: verify all read `0 V` (`COAST`) immediately on power-up and reset.
3. Verify multimeter pack voltage matches telemetry `bv` within `±0.15 V`; adjust `BATTERY_DIVIDER_RATIO` in `firmware/include/one_core_config.h` if needed.

### Stage 2 — Automated Restrained Fault Validation
1. Connect host laptop to SoftAP `OneCore-Brain` (`192.168.4.1`).
2. Run:
   ```bash
   python3 tools/hil/hil_runner.py --host 192.168.4.1 --port 4210 --mode hil
   ```
3. Confirm `7/7 passed` (`authority_takeover_idle_safe`, `corrupt_crc_rejected`, `competing_source_rejected`, `cmd_watchdog_ignores_ping`, `learn_and_sequence_execution`, `universal_estop_and_explicit_recovery`, `downstream_link_loss_watchdog`).
4. Confirm link-loss failsafe stops TT wheels and detaches servos in `<= 1.7 s` (`LINK_TIMEOUT_MS = 1500 ms`).

### Stage 3 — Physical Actuator, Reversal, Battery & Android Lifecycle Checks
1. **Android Connect & Direct Control**: Open One-Core Android app, connect to `192.168.4.1:4210`, verify `IDLE_SAFE`, tap `ARM`, command gentle pan/tilt and TT forward/reverse. Confirm `120 ms` pause at `0%` coast during forward->reverse transitions (no H-bridge brownout).
2. **Android Background / Tab Switch**: While driving TT wheels unloaded, switch from `CONTROL` to `SEQUENCE` tab -> wheels must stop immediately. Resume direct drive and press Android Home (background app) -> brain must transition to `IDLE_SAFE` and stop wheels. Reopen app -> brain must remain `IDLE_SAFE` (no auto-arm or command replay).
3. **Obstacle Safety**: Place hand `< 15 cm` in front of HC-SR04 during `ACTIVE_TRACK` approach or `DRIVE_TT` sequence -> forward TT motion must halt immediately.
4. **On-Device Learning & Reboot Persistence**: Present two distinct sensor poses, tap `Teach Sample` for Intent `#0` and `#1`, tap `Save to ESP32`, power-cycle ESP32-S3, reconnect -> verify `Learned Classes: 2/8`, accurate classification, and `IDLE_SAFE` boot state.
5. **Low-Battery Cutoff**: Use bench PSU to drop supply from `7.4 V` to `6.2 V` for `> 600 ms` -> verify `FAILSAFE (LOW_BATTERY)` with motors `COAST` and servos detached; verify `clear_fault` is rejected at `6.2 V` and accepted only above `6.6 V` (`IDLE_SAFE`).

## 4. Recorded Evidence Log (`v0.2.0-rc.1`)

- **Environment**: Ubuntu 24.04 VM, `g++ 13.3.0`, CMake `3.28.3`, PlatformIO `6.2.0` (`espressif32@6.9.0`, `Unity@2.6.1`), JDK 21 / Gradle 8.8 / Android SDK 35, Python 3.12.16.
- **Portable Core CMake & CTest (`core/`)**: **PASS** (`libone_core.so`, `libone_core_static.a`, `one_core_node`, `test_core_portable` 1/1 passed, `0 warnings`) — *build verified, simulator tested*.
- **Initial Incubation & Cross-System Transfer (`tools/incubate.py`)**: **PASS** (`SEED -> SPROUTING -> ADAPTING -> INCUBATED`; held-out noisy intent accuracy `100.0% (24/24)`; biased tracking lock error `0.61°`; NLMS trim `+1.52° / -0.77°`, gain `0.82x`, `safety_bounds_ok=true`; Gen-1→Gen-2 Brain Capsule TCP transfer verified; corrupt capsule rejected) — *simulator tested*.
- **Firmware Native (`pio test -e native -v`)**: **PASS** (`8/8 succeeded`, `0 warnings`, `3.84s`) — *simulator tested*.
- **ESP32-S3 Build (`pio run -e esp32s3`)**: **PASS** (`RAM 16.0% / 52,276 B`, `Flash 22.2% / 743,593 B`) — *build verified*.
- **Gate D Integration (`hil_runner.py --mode sim` on `one_core_node`)**: **PASS** (`8/8 passed`, observed link-loss watchdog latency `1510 ms`) — *simulator tested*.
- **Android Suite (`./gradlew testDebugUnitTest lintDebug assembleDebug`)**: **PASS** (`7/7` JUnit tests passed: `ControlSafetyPolicyTest` 2/2, `LocalStoreTest` 1/1, `ProtocolCodecTest` 4/4 including Brain Capsule CRC/import; `lintDebug` clean; `app-debug.apk` built) — *build verified, unit tested*.
- **Windows MSVC DLL & Incubation (`windows-latest` CI)**: Verified via `.github/workflows/ci.yml` (`core-windows` job).
- **Gate E HIL**: **BLOCKED** (physical ESP32-S3/actuators unavailable in VM).
