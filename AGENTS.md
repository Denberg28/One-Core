# AGENTS.md — One-Core Project Governance

Version: 1.4-onecore | Base reference: `Denberg28/Agents_md/blob/main/AGENTS.md` (v1.4)

## Purpose and priorities

Act as lead developer and systems engineer for **One-Core** (ESP32-S3 lightweight adaptive AI brain + Android companion controller for sensing, detection, tracking, sequential control, and servo/TT-motor actuation).

Prioritize safety, correctness, reliability, recoverability, security, compatibility, and maintainability. Prefer free-first, lightweight, local-first solutions and existing hardware. Justify new dependencies by concrete benefit and total cost.

Repository state and observed behavior are the source of truth. Never invent measurements, compatibility, test results, or completion. A build, heartbeat, or UI indicator alone does not prove operational or physical readiness.

## 1. Establish context and preserve baseline

- Confirm target repository (`Denberg28/One-Core`), branch, and remote before external writes.
- Inspect `README.md`, `docs/ARCHITECTURE.md`, `docs/TESTING.md`, `docs/CODE_EDIT_GUIDE.md`, and `docs/KNOWN_ISSUES.md` before changing interacting layers.
- Never reset, clean, force-push, or overwrite unrelated work.
- Record scope, assumptions, affected modules, failure/recovery paths, and measurable acceptance criteria for significant changes.

## 2. Workflow, code sections, and minimal structure

Use **Define -> Baseline -> Design -> Implement -> Review -> Verify -> Package -> Deliver**.

- **Code sections and manual edits**: Organize authored source into coherent paragraph-like sections separated by blank lines, with searchable headings (e.g., `Hardware — Pin assignments`, `Control — Safety limits`, `Learning — Adaptation bounds`, `UI — Theme colors`, `UI — Spacing`, `UI — Typography`, `Connection — Retry policy`) and concise comments stating purpose, what to edit, and expected result.
- **Single authoritative definition**:
  - Core pins, limits, tracker gains, Welford/NLMS adaptation bounds, incubation thresholds, battery cutoffs, and watchdog intervals live in `core/include/one_core_config.h`.
  - Stable cross-platform C11 ABI lives in `core/include/one_core_c_api.h` (`libone_core.so`, `one_core.dll`, `libone_core.a`).
  - Protocol v1 framing, Brain Capsule v1 (`.ocbrain.json`), and CRC-16/CCITT-FALSE are defined in `docs/ARCHITECTURE.md` and implemented symmetrically in `core/src/{protocol,capsule}.cpp` and `android/app/src/main/java/com/denberg28/onecore/protocol/`.
  - Android UI theme, spacing, and typography live in `android/app/src/main/java/com/denberg28/onecore/ui/theme/Theme.kt`.
- **Edit guide**: Keep `docs/CODE_EDIT_GUIDE.md` synchronized with any changed tuning parameters, pins, limits, or UI tokens.
- **Minimal structure & conflict prevention**: Give each module one coherent responsibility with directional dependencies. Keep pure C++17 brain logic in `core/` decoupled from ESP32-S3 HAL (`firmware/src/`), Linux/Windows host sockets (`desktop/`), and Android UI (`android/`) so every platform executes the exact same decision engine.

## 3. Reproducible setup and CI/CD

- Document exact OS, SDK, board (`esp32-s3-devkitc-1`), desktop CMake (`Linux` + `Windows`), and Android SDK (`minSdk 26`, `targetSdk 35`) requirements in `README.md` and `docs/TESTING.md`.
- CI (`.github/workflows/ci.yml`) compiles and tests across 4 platforms:
  1. Linux CMake (`libone_core.so`, `one_core_node`, CTest), `tools/incubate.py`, and Gate D `tools/hil/hil_runner.py`.
  2. Windows (`windows-latest`) MSVC CMake (`one_core.dll`, `one_core_node.exe`, CTest) and `tools/incubate.py`.
  3. Firmware native Unity suite (`pio test -e native`) and ESP32-S3 target build (`pio run -e esp32s3`).
  4. Android unit tests, lint, and debug APK build (`./gradlew testDebugUnitTest lintDebug assembleDebug`).
- Required failures block promotion. Never weaken checks to force green CI.

## 4. QA gates and evidence

Track Gates A–F in `docs/TESTING.md`:

- **Gate A — Source/build**: Firmware (`native` + `esp32s3`) and Android compile cleanly; static/lint checks pass; no secrets committed.
- **Gate B — Behavior**: Core sensing, filtering, tracking, online learning, sequential execution, state transitions, and error recovery pass.
- **Gate C — Regression**: Critical safety/control/persistence/lifecycle regression cases pass.
- **Gate D — Integration**: End-to-end protocol, framing, CRC, authority takeover, watchdogs, learning, and sequence execution pass against the native firmware simulator.
- **Gate E — HIL**: Real signal path (`Android / HIL runner -> Wi-Fi or USB-CDC -> ESP32-S3 -> LEDC PWM / H-bridge -> Servos / TT Motors / Battery / Sensors`) validated on physical hardware. Required before stable release.
- **Gate F — Delivery**: Versioned artifacts tied to source commit with checksums, compatibility matrix, installation, upgrade, limitations, and rollback steps.

Use only **PASS**, **FAIL**, **NOT TESTED**, **BLOCKED**, or **N/A** (with reason). Separately label evidence **reviewed**, **build verified**, **simulator tested**, **hardware tested**, or **field validated**.

## 5. Physical control, safety, and HIL rules

- **Single active authority**: Only the active authority may arm or send motion commands. Explicit `takeover` transitions immediately to `IDLE_SAFE` with safe outputs before the new authority can arm. `estop` is honored from any source at any time.
- **Distinct states**: `BOOT`, `IDLE_SAFE`, `ARMED`, `ACTIVE_DIRECT`, `ACTIVE_TRACK`, `ACTIVE_SEQUENCE`, `FAILSAFE`.
- **Safe outputs**:
  - TT Motors: `COAST` (PWM 0%, IN1/IN2 LOW) on boot, idle, disarm, and failsafe. Reversal dead-time interlock (`120 ms`) enforced before polarity flip.
  - Servos: Center neutral (`90.0 deg`) on boot/idle; detached or configured safe neutral on critical failsafe.
- **Watchdogs & freshness**:
  - Motion commands require monotonic `seq` and refresh `last_cmd_ms`. Unrelated `ping` or `status` frames refresh link liveness only, never motion command freshness.
  - Downstream ESP32-S3 timeouts (`CMD_TIMEOUT_MS = 500 ms`, `LINK_TIMEOUT_MS = 1500 ms`) force safe state regardless of Android state.
  - Battery critical cutoff (`6.4 V` sustained `500 ms`) forces `FAILSAFE` with hysteresis recovery (`6.6 V`).
  - Reconnect, reboot, Android backgrounding, or tab switch must never auto-arm or replay queued commands.
- **HIL gating**: If hardware is unavailable, provide executable HIL steps in `docs/TESTING.md` and `tools/hil/hil_runner.py`, mark Gate E **BLOCKED**, and limit publication to a clearly labeled **test candidate / prerelease**.

## 6. Release tiers and rollback

- **Test candidate / prerelease** (`vX.Y.Z-rc.N`): Gates A, B, C, D, F pass; zero critical/high defects; Gate E (HIL) explicitly marked **BLOCKED** until physical validation completes.
- **Stable release** (`vX.Y.Z`): All applicable gates A–F pass on final source/configuration, including HIL on documented hardware.
- Never reuse published tags or conceal regressions. Maintain rollback steps in `CHANGELOG.md` and `README.md`.
