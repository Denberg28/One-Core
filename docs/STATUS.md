# One-Core Development & Incubation Checkpoint

Compact continuity checkpoint per `AGENTS.md` §2.3. Resume future daily/weekly sessions from this verified state without repeating discovery.

## 1. Scope & Authorization
- **Repository**: `Denberg28/One-Core` (public, local-first, zero cloud dependencies)
- **Active Branch**: `feat/one-core-incubation-phase2-v0.3` (baselines preserved on `feat/one-core-v0.1.0-rc.1` @ `8c88af4` and `feat/one-core-portable-incubation-v0.2` @ `1a39a2b`)
- **Release Tier**: Test Candidate / Prerelease (`v0.3.0-rc.1`) — **NOT** eligible for Stable Release until Gate E (Physical HIL) passes.
- **Quota / Scheduling Note**: Live subscription daily/weekly quota telemetry and unattended cross-session scheduling are not exposed to the agent runtime; no remaining quota percentage is inferred or hard-coded. Each session runs focused, incremental, high-ROI milestones and updates this checkpoint.

## 2. Completed Incubation Milestones
- **v0.1.0-rc.1 (`8c88af4`)**: ESP32-S3 firmware + Android companion + Protocol v1 + safety state machine + watchdogs + HIL runner (`CI #46103907428` PASS).
- **v0.2.0-rc.1 (`1a39a2b`)**: Standalone portable `core/` module (`C++17` + `C11 ABI`), Linux/Windows `one_core_node`, Python `ctypes` SDK, Brain Capsule v1 (`.ocbrain.json`), Welford learning, Initial Incubation (`SEED -> INCUBATED`, Gen 1 → Gen 2 TCP transfer), 4-platform CI (`CI #46105895079` PASS on Linux, Windows MSVC, ESP32-S3, Android).
- **v0.3.0-rc.1 (current branch)**: Distributed Brain Capsule merge (`merge_capsule` / `onecore_merge_capsule`), live-sensor drift reinforcement (`reinforceWithFeatures`), `tools/capsule_tool.py` CLI, Phase 2 Incubation (moving target + battery sag, `+0.12` IR drift recovery, distributed Gen-3 merge, 5,000-tick endurance), Android `Merge` vs. `Replace` capsule UI.

## 3. Blockers
- **Gate E (Physical HIL)**: **BLOCKED** — physical ESP32-S3-DevKitC-1, servos, TT motors, H-bridge, 2S battery divider, and ultrasonic/IR sensors are not connected to the build VM.
- **GitHub Release Binary Asset Upload**: `uploads.github.com` is outside the VM's GitHub proxy token scope (all 4-platform artifacts are built and uploaded via GitHub Actions CI + packaged locally in `dist/`).

## 4. Next Executable Steps (For Next Session)
1. **Hardware Validation (Highest Priority)**: Flash `dist/one-core-v0.3.0-rc.1/firmware/*.bin` to `esp32-s3-devkitc-1`, run `python3 tools/hil/hil_runner.py --host 192.168.4.1 --port 4210 --mode hil` unloaded, and push `one_core_merged_gen3.ocbrain.json` via `python3 tools/capsule_tool.py push ... --host 192.168.4.1 --merge`.
2. **Software Incubation Phase 3 (If Hardware Still Pending)**: Add Android CameraX lightweight color/centroid target tracker feeding `type: "target"` directly to ESP32-S3 + Android USB-OTG serial transport + Android NDK JNI binding to `core/` for offline on-phone simulation/training.
