# Known Issues & Current Limitations

## Release-Blocking (Stable Release Only)

1. **Gate E (Hardware-in-the-Loop) is BLOCKED**:
   - Physical ESP32-S3, servos, TT DC gear motors, H-bridge driver, 2S battery divider, and ultrasonic/IR sensors are not attached to the build VM.
   - Impact: Eligible only for a clearly labeled **test candidate / prerelease (`v0.1.0-rc.1`)**, NOT a stable release.
   - Resolution: Execute the HIL checklist in `docs/TESTING.md` using `tools/hil/hil_runner.py --mode hil` on restrained hardware first, then record observed measurements.

## Non-Critical MVP Limitations

1. **Android Debug Signing**:
   - The candidate APK (`one-core-v0.1.0-rc.1-debug.apk`) is debug-signed for controlled local bench testing. Release keystore provisioning is deferred until pre-stable signing setup (never commit signing keys to git).
2. **Wi-Fi SoftAP Default Credentials**:
   - `WIFI_AP_PASS` (`onecore1234`) in `firmware/include/one_core_config.h` is a local bench default for isolated SoftAP control. Change before shared-space deployment.
3. **Target Vision Input**:
   - Target observations (`type: "target"`) accept normalized `(x, y)` error and confidence from the Android companion or an external sensor/camera node. Built-in Android CameraX/on-phone optical tracking is planned for `v0.2.0`.
4. **USB-CDC Serial on Android**:
   - ESP32-S3 firmware natively serves identical protocol framing over both Wi-Fi TCP (`4210`) and USB-CDC Serial (`115200`). Android MVP currently uses Wi-Fi TCP; Android USB-OTG serial transport is planned for `v0.2.0`.
