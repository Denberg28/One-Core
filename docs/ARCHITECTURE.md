# One-Core Architecture & Interface Specification

Version: `0.1.0-rc.1` | Protocol: `v1`

## 1. System Overview

**One-Core** is a local-first, lightweight adaptive AI brain running on an **ESP32-S3** microcontroller paired with an **Android** companion app. It senses local sensors and battery health, detects user-taught intents on-device, tracks targets with bounded online adaptation, executes ordered task sequences, and commands servo and TT DC gear motors under deterministic safety enforcement.

```text
Android Companion (Kotlin/Compose)
  ├─ LocalStore (app-private JSON: profiles, intent names, sequences)
  ├─ ControlSafetyPolicy (background disarm, tab-switch throttle zeroing)
  └─ OneCoreClient (TCP:4210 NDJSON + CRC-16/CCITT-FALSE)
          │
          ▼  (Wi-Fi SoftAP "OneCore-Brain" 192.168.4.1:4210 or USB-CDC 115200)
ESP32-S3 Firmware (50 Hz deterministic loop + 3 s hardware WDT)
  ├─ Protocol Codec (CRC-16 verify, v1 schema, monotonic seq, zero heap)
  ├─ SensorFilter (5-pt median spike rejection, EMA, 4D features, battery debounce)
  ├─ AdaptiveLearner (8-class nearest-centroid intent ML + bounded NLMS trim/gain)
  ├─ TargetTracker (2-axis alpha-beta estimator + critically-damped rate control)
  ├─ SequenceEngine (up to 16 steps: MOVE_SERVO, DRIVE_TT, TRACK_TARGET, WAIT_*)
  ├─ SafetyController (authority, watchdogs, battery cutoff, servo slew, TT dead-time)
  └─ ESP32-S3 HAL (LEDC 50 Hz Servos, 1 kHz H-Bridge TT Motors, ADC, HC-SR04, NVS)
```

## 2. Control Authority & Safety State Machine

### States
- `BOOT`: Startup before initialization completes; actuators forced safe (`COAST` / PWM 0).
- `IDLE_SAFE`: Connected or standalone safe standby; TT motors in `COAST`, servos disabled/neutral.
- `ARMED`: Active authority has explicitly armed the brain; servos enabled at hold pose, TT motors `COAST`.
- `ACTIVE_DIRECT`: Direct pan/tilt & TT motor commands active; requires fresh `cmd` packets (`<= 500 ms`).
- `ACTIVE_TRACK`: Closed-loop target tracking + bounded NLMS trim/gain adaptation active.
- `ACTIVE_SEQUENCE`: Deterministic multi-step `SequenceEngine` active; returns to `ARMED` upon completion or step timeout.
- `FAILSAFE`: Latched fault (`ESTOP`, `LINK_TIMEOUT`, `LOW_BATTERY`, `SENSOR_FAULT`). TT motors forced `COAST`, servos detached (`FAILSAFE_SERVO_DETACH = true`).

### Authority & Recovery Rules
1. **Single active authority**: First client sending `hello` owns authority. Competing clients receive `NACK (AUTHORITY_CONFLICT)` unless they send explicit `takeover`.
2. **Safe takeover & reconnect**: `takeover` or re-`hello` immediately drops the brain to `IDLE_SAFE` with safe outputs. Reconnect or reboot **never** auto-arms or replays queued commands.
3. **Universal E-STOP**: `estop` is honored from **any** source in **any** state and immediately latches `FAILSAFE (ESTOP)`.
4. **Separate motion vs. link watchdogs**:
   - `ping` refreshes `last_rx_ms` (link liveness) only; it **never** refreshes `last_cmd_ms`.
   - In `ACTIVE_DIRECT`, silence > `CMD_TIMEOUT_MS` (`500 ms`) drops to `ARMED` (TT motors immediately `COAST`).
   - Any armed/active state with no valid packet > `LINK_TIMEOUT_MS` (`1500 ms`) enters `FAILSAFE (LINK_TIMEOUT)`.
5. **Explicit recovery**: Exiting `FAILSAFE` requires the underlying fault condition to clear (e.g., battery `>= 6.6 V` hysteresis) and an explicit `clear_fault` command, which transitions to `IDLE_SAFE` (requiring a subsequent `arm` command to re-energize).

## 3. Hardware Pin Map & Electrical Limits (`esp32-s3-devkitc-1`)

All values are defined authoritatively in [`firmware/include/one_core_config.h`](../firmware/include/one_core_config.h).

| Signal | GPIO | Mode / Spec | Safe / Boot State |
| --- | --- | --- | --- |
| Pan Servo PWM | GPIO 4 | LEDC Ch0, 50 Hz, 14-bit, 500–2500 us (`15°–165°`) | PWM 0 (detached) |
| Tilt Servo PWM | GPIO 5 | LEDC Ch1, 50 Hz, 14-bit, 500–2500 us (`25°–155°`) | PWM 0 (detached) |
| TT Left PWM / IN1 / IN2 | GPIO 6 / 7 / 15 | LEDC Ch2, 1 kHz, 10-bit (max 85% duty) | LOW / LOW / PWM 0 (`COAST`) |
| TT Right PWM / IN1 / IN2 | GPIO 16 / 17 / 18 | LEDC Ch3, 1 kHz, 10-bit (max 85% duty) | LOW / LOW / PWM 0 (`COAST`) |
| Battery Voltage ADC | GPIO 1 (`ADC1_CH0`) | 2S Li-ion/LiPo divider (`ratio 4.03`: 100k/33k) | Warn `6.8 V`, Cutoff `6.4 V` (500 ms), Recover `6.6 V` |
| Ultrasonic Trig / Echo | GPIO 9 / GPIO 10 | HC-SR04 (use 5 V -> 3.3 V divider on Echo; 12 ms cap) | Trig LOW |
| IR Left / IR Right / Aux | GPIO 2 / 3 / 8 | `ADC1` 12-bit normalized `[0..1]` | Input |

- **TT Motor Reversal Dead-Time Interlock**: Polarity reversals enforce `120 ms` at `0%` PWM (`COAST`) before energizing the opposite H-bridge direction.
- **Obstacle Clearance**: Forward TT drive in `ACTIVE_TRACK` and `DRIVE_TT` sequence steps halts when filtered distance `<= 15.0 cm`.

## 4. Protocol v1 & Brain Capsule v1 Specification

- **Framing**: Single-line JSON UTF-8 payload followed by `*<4-HEX-CRC16>\n` (`MAX_FRAME_LEN = 2048`).
- **CRC-16**: `CRC-16/CCITT-FALSE` (polynomial `0x1021`, init `0xFFFF`, check vector `"123456789" -> 0x29B1`).
- **Client Commands**:
  - `hello`, `takeover`, `ping`, `arm`, `disarm`, `estop`, `clear_fault`, `status`, `save_profile`
  - `mode`: `{"v":1,"seq":N,"src":"id","type":"mode","mode":"direct|track|sequence"}`
  - `cmd`: `{"v":1,"seq":N,"src":"id","type":"cmd","pan":90.0,"tilt":90.0,"left":0.0,"right":0.0}`
  - `target`: `{"v":1,"seq":N,"src":"id","type":"target","x":0.0,"y":0.0,"dist":45.0,"conf":0.9,"approach":0}`
  - `learn_sample`: `{"v":1,"seq":N,"src":"id","type":"learn_sample","cls":0,"use_live":1,"pan":90.0,"tilt":90.0,"tt":0.0}`
  - `learn_feedback`: `{"v":1,"seq":N,"src":"id","type":"learn_feedback","cls":0,"ok":1}`
  - `learn_reset`: `{"v":1,"seq":N,"src":"id","type":"learn_reset","all":1}`
  - `seq_upload`: `{"v":1,"seq":N,"src":"id","type":"seq_upload","steps":"op,p1,p2,timeout_ms;..."}`
  - `seq_start`, `seq_stop`
  - `export_capsule`: returns atomic Brain Capsule frame (`"type":"capsule","cv":1,...*XXXX\n`)
  - `import_capsule`: transfers verified Brain Capsule onto target host, increments `gen`, and forces `IDLE_SAFE` (never auto-arms)
- **Brain Responses**: `ack`, `nack`, `capsule`, and `telem` (10 Hz, including additive growth fields `gen`, `stg`, `exp`, `acc`, `plat`).

## 5. On-Device Learning, Incubation & Cross-System Portability

- **Welford Prototype Classifier**: 8-class online classifier in 4D normalized sensor space `[dist/200cm, ir_l, ir_r, aux]` tracking running mean (`centroid`) and diagonal variance (`variance`) per sensor channel, scored by dimension-normalized RMS Mahalanobis distance. Supports `learn_feedback` reinforcement.
- **Bounded NLMS Adaptation**: Updates `pan_trim_deg`, `tilt_trim_deg` (clamped `±10.0°`) only during quasi-static near-target errors (`|err| < 0.15`, `|vel| < 0.25`), and adapts `gain_scale` (clamped `0.65x–1.35x`).
- **Incubation Promotion**: `SEED -> SPROUTING -> ADAPTING -> INCUBATED` based on active classes (`>= 2`), experience samples (`>= 40`), verified intent accuracy (`>= 80%`), tracking locks (`>= 1`), and intact safety bounds.
- **Stable C11 ABI & Brain Capsules**: `core/include/one_core_c_api.h` exposes `libone_core.so` (Linux) and `one_core.dll` (Windows) for Python `ctypes`, Rust, C#, and Android JNI. `.ocbrain.json` capsules transfer learned state losslessly across all 4 platforms regardless of endianness or CPU architecture.

## 6. Version Compatibility Matrix

| Component | Version | Protocol / Capsule | Platform |
| --- | --- | --- | --- |
| Portable Core (`core/`) | `0.2.0-rc.1` | `v1` / `cv1` | ESP32-S3, Linux, Windows, Android |
| ESP32-S3 Firmware (`firmware/`) | `0.2.0-rc.1` | `v1` / `cv1` | `esp32-s3-devkitc-1` |
| Desktop Host Node (`desktop/one_core_node.cpp`) | `0.2.0-rc.1` | `v1` / `cv1` | Linux (POSIX) & Windows (Winsock2) |
| Python SDK (`sdk/python/one_core_sdk.py`) | `0.2.0-rc.1` | `v1` / `cv1` | Linux & Windows (Python 3.10+ stdlib) |
| Android Companion (`com.denberg28.onecore`) | `0.2.0-rc.1` | `v1` / `cv1` | Android (`minSdk 26`, `targetSdk 35`) |
| HIL & Incubation Runners (`tools/`) | `0.2.0-rc.1` | `v1` / `cv1` | Linux & Windows |
