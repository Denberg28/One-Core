#include <Arduino.h>
#include <WiFi.h>
#include <esp_task_wdt.h>

#include "hal_actuators.h"
#include "hal_sensors.h"
#include "hal_storage.h"
#include "one_core_brain.h"
#include "one_core_config.h"
#include "protocol.h"

/* ============================================================================
   ESP32-S3 Firmware Entry Point (firmware/src/main.cpp)
   Runs OneCoreBrain at 50 Hz with hardware task watchdog protection, serving
   identical NDJSON*CRC16 framing over Wi-Fi SoftAP TCP:4210 and USB-CDC Serial.
   ============================================================================ */

namespace {

onecore::HalActuators g_actuators;
onecore::HalSensors g_sensors;
onecore::HalStorage g_storage;
onecore::OneCoreBrain g_brain;

WiFiServer g_tcp_server(onecore::TCP_CONTROL_PORT);
WiFiClient g_tcp_client;

// Bounded per-transport line buffers (reject oversized frames without heap growth)
struct LineBuffer {
  char data[onecore::MAX_FRAME_LEN + 2];
  size_t len = 0;
  bool overflow = false;
};

LineBuffer g_serial_buf;
LineBuffer g_tcp_buf;
char g_resp_buf[onecore::MAX_FRAME_LEN + 16];

uint32_t g_last_tick_ms = 0;
uint32_t g_last_telem_ms = 0;

template <typename StreamT>
void pollStream(StreamT& stream, LineBuffer& buf, uint32_t now_ms) {
  while (stream.available() > 0) {
    const int ch = stream.read();
    if (ch < 0) break;
    if (ch == '\n') {
      if (!buf.overflow && buf.len > 0) {
        buf.data[buf.len] = '\0';
        const size_t resp_len = g_brain.handleFrame(
            buf.data, buf.len, now_ms, g_resp_buf, sizeof(g_resp_buf));
        if (resp_len > 0) {
          stream.write(reinterpret_cast<const uint8_t*>(g_resp_buf), resp_len);
        }
      } else if (buf.overflow) {
        const size_t nlen = onecore::formatNack(
            g_resp_buf, sizeof(g_resp_buf), 0, onecore::NackCode::BAD_FORMAT,
            "frame overflow");
        if (nlen > 0) {
          stream.write(reinterpret_cast<const uint8_t*>(g_resp_buf), nlen);
        }
      }
      buf.len = 0;
      buf.overflow = false;
    } else if (ch != '\r') {
      if (buf.len < onecore::MAX_FRAME_LEN) {
        buf.data[buf.len++] = static_cast<char>(ch);
      } else {
        buf.overflow = true;
      }
    }
  }
}

}  // namespace

void setup() {
  // 1) Force safe actuator outputs immediately on boot before Wi-Fi or sensors init.
  g_actuators.begin();
  g_sensors.begin();
  g_storage.begin();

  Serial.begin(onecore::SERIAL_BAUD_RATE);

  // 2) Initialize deterministic AI brain & restore verified local NVS profile if present.
  const uint32_t now_ms = millis();
  g_brain.init(now_ms, &g_storage);

  // 3) Bring up local Wi-Fi SoftAP (zero cloud dependency) + TCP control server.
  WiFi.mode(WIFI_AP);
  WiFi.softAP(onecore::WIFI_AP_SSID, onecore::WIFI_AP_PASS);
  g_tcp_server.begin();
  g_tcp_server.setNoDelay(true);

  // 4) Enable ESP32 hardware task watchdog to reset to safe outputs on hang.
  esp_task_wdt_init(onecore::HW_WDT_TIMEOUT_SEC, true);
  esp_task_wdt_add(nullptr);

  g_last_tick_ms = now_ms;
  g_last_telem_ms = now_ms;
}

void loop() {
  esp_task_wdt_reset();
  const uint32_t now_ms = millis();

  // Accept incoming TCP client (single active socket; replaces disconnected client).
  if (g_tcp_server.hasClient()) {
    WiFiClient incoming = g_tcp_server.available();
    if (!g_tcp_client || !g_tcp_client.connected()) {
      g_tcp_client = incoming;
      g_tcp_client.setNoDelay(true);
      g_tcp_buf.len = 0;
      g_tcp_buf.overflow = false;
    } else {
      // Allow a second client to send takeover/estop/status by replacing dead or extra socket cleanly.
      incoming.setNoDelay(true);
      if (g_tcp_client.connected()) {
        g_tcp_client.stop();
      }
      g_tcp_client = incoming;
      g_tcp_buf.len = 0;
      g_tcp_buf.overflow = false;
    }
  }

  // Poll USB-CDC Serial and TCP transports (non-blocking)
  pollStream(Serial, g_serial_buf, now_ms);
  if (g_tcp_client && g_tcp_client.connected()) {
    pollStream(g_tcp_client, g_tcp_buf, now_ms);
  }

  // 50 Hz deterministic control tick
  if ((now_ms - g_last_tick_ms) >= onecore::CONTROL_PERIOD_MS) {
    g_last_tick_ms = now_ms;
    const onecore::SensorRaw raw = g_sensors.sample();
    const onecore::ActuatorOutput out = g_brain.tick(now_ms, raw);
    g_actuators.apply(out);
  }

  // 10 Hz telemetry emission
  if ((now_ms - g_last_telem_ms) >= onecore::TELEMETRY_PERIOD_MS) {
    g_last_telem_ms = now_ms;
    const onecore::TelemetrySnapshot snap = g_brain.snapshot(now_ms);
    const size_t tlen =
        onecore::formatTelemetry(g_resp_buf, sizeof(g_resp_buf), snap);
    if (tlen > 0) {
      if (g_tcp_client && g_tcp_client.connected()) {
        g_tcp_client.write(reinterpret_cast<const uint8_t*>(g_resp_buf), tlen);
      }
      if (Serial) {
        Serial.write(reinterpret_cast<const uint8_t*>(g_resp_buf), tlen);
      }
    }
  }
}
