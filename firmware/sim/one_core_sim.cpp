#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <unistd.h>

#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>

#include "one_core_brain.h"
#include "one_core_config.h"
#include "protocol.h"

/* ============================================================================
   One-Core Native Firmware Simulator (firmware/sim/one_core_sim.cpp)
   Runs the EXACT C++17 OneCoreBrain engine over TCP on Linux with a virtual
   plant (servos, TT motors, battery, sensors) and local file persistence.
   Used for Gate D integration/fault testing and Android simulator preview.
   ============================================================================ */

namespace {

volatile sig_atomic_t g_running = 1;

void handleSignal(int) { g_running = 0; }

class FilePersistence : public onecore::PersistenceBackend {
 public:
  explicit FilePersistence(const std::string& path) : path_(path) {}

  bool save(const onecore::PersistedBrainState& state) override {
    std::ofstream ofs(path_, std::ios::binary | std::ios::trunc);
    if (!ofs) return false;
    ofs.write(reinterpret_cast<const char*>(&state), sizeof(state));
    return ofs.good();
  }

  bool load(onecore::PersistedBrainState& out_state) override {
    std::ifstream ifs(path_, std::ios::binary);
    if (!ifs) return false;
    ifs.read(reinterpret_cast<char*>(&out_state), sizeof(out_state));
    return ifs.gcount() == static_cast<std::streamsize>(sizeof(out_state));
  }

 private:
  std::string path_;
};

uint32_t monotonicMs() {
  using namespace std::chrono;
  static const auto start = steady_clock::now();
  return static_cast<uint32_t>(
      duration_cast<milliseconds>(steady_clock::now() - start).count());
}

void setNonBlocking(int fd) {
  const int flags = fcntl(fd, F_GETFL, 0);
  if (flags >= 0) fcntl(fd, F_SETFL, flags | O_NONBLOCK);
}

}  // namespace

int main(int argc, char** argv) {
  uint16_t port = onecore::TCP_CONTROL_PORT;
  std::string state_file = "/tmp/one_core_sim_state.bin";
  for (int i = 1; i < argc; ++i) {
    if (std::strcmp(argv[i], "--port") == 0 && i + 1 < argc) {
      port = static_cast<uint16_t>(std::atoi(argv[++i]));
    } else if (std::strcmp(argv[i], "--state") == 0 && i + 1 < argc) {
      state_file = argv[++i];
    }
  }

  std::signal(SIGINT, handleSignal);
  std::signal(SIGTERM, handleSignal);
  std::signal(SIGPIPE, SIG_IGN);

  const int srv_fd = socket(AF_INET, SOCK_STREAM, 0);
  if (srv_fd < 0) {
    std::perror("socket");
    return 1;
  }

  int opt = 1;
  setsockopt(srv_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_addr.s_addr = htonl(INADDR_ANY);
  addr.sin_port = htons(port);

  if (bind(srv_fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0) {
    std::perror("bind");
    close(srv_fd);
    return 1;
  }
  if (listen(srv_fd, 4) < 0) {
    std::perror("listen");
    close(srv_fd);
    return 1;
  }
  setNonBlocking(srv_fd);

  FilePersistence store(state_file);
  onecore::OneCoreBrain brain;
  brain.init(monotonicMs(), &store);

  // Virtual plant state (can be nudged via SIM_INJECT lines for fault testing)
  onecore::SensorRaw plant;
  plant.distance_cm = 65.0f;
  plant.ir_left = 0.15f;
  plant.ir_right = 0.15f;
  plant.aux = 0.10f;
  plant.battery_v = 7.60f;
  plant.distance_valid = true;

  std::printf("[one_core_sim] listening on 0.0.0.0:%u (fw=%s, proto=v%u)\n",
              static_cast<unsigned>(port), onecore::FW_VERSION,
              static_cast<unsigned>(onecore::PROTO_VERSION));
  std::fflush(stdout);

  int client_fd = -1;
  std::string rx_buf;
  char resp_buf[onecore::MAX_FRAME_LEN + 16];

  uint32_t last_tick_ms = monotonicMs();
  uint32_t last_telem_ms = last_tick_ms;

  while (g_running) {
    const uint32_t now_ms = monotonicMs();

    // Accept incoming TCP client
    const int incoming = accept(srv_fd, nullptr, nullptr);
    if (incoming >= 0) {
      if (client_fd >= 0) close(client_fd);
      client_fd = incoming;
      int nodelay = 1;
      setsockopt(client_fd, IPPROTO_TCP, TCP_NODELAY, &nodelay, sizeof(nodelay));
      setNonBlocking(client_fd);
      rx_buf.clear();
    }

    // Read & process client lines
    if (client_fd >= 0) {
      char chunk[512];
      const ssize_t n = recv(client_fd, chunk, sizeof(chunk), 0);
      if (n > 0) {
        rx_buf.append(chunk, static_cast<size_t>(n));
        size_t pos = 0;
        while ((pos = rx_buf.find('\n')) != std::string::npos) {
          std::string line = rx_buf.substr(0, pos + 1);
          rx_buf.erase(0, pos + 1);

          // Simulator-only plant fault injection hook (never compiled into ESP32-S3 firmware)
          if (line.rfind("SIM_BATT ", 0) == 0) {
            plant.battery_v = std::strtof(line.c_str() + 9, nullptr);
            continue;
          }
          if (line.rfind("SIM_SENSOR ", 0) == 0) {
            float d = 65.0f, il = 0.15f, ir = 0.15f, ax = 0.10f;
            if (std::sscanf(line.c_str() + 11, "%f %f %f %f", &d, &il, &ir, &ax) == 4) {
              plant.distance_cm = d;
              plant.ir_left = il;
              plant.ir_right = ir;
              plant.aux = ax;
            }
            continue;
          }

          const size_t rlen = brain.handleFrame(line.c_str(), line.size(),
                                                now_ms, resp_buf,
                                                sizeof(resp_buf));
          if (rlen > 0) {
            (void)send(client_fd, resp_buf, rlen, MSG_NOSIGNAL);
          }
        }
        if (rx_buf.size() > onecore::MAX_FRAME_LEN * 2) {
          rx_buf.clear();
        }
      } else if (n == 0) {
        close(client_fd);
        client_fd = -1;
        rx_buf.clear();
      }
    }

    // 50 Hz deterministic brain tick
    if ((now_ms - last_tick_ms) >= onecore::CONTROL_PERIOD_MS) {
      last_tick_ms = now_ms;
      (void)brain.tick(now_ms, plant);
    }

    // 10 Hz telemetry emission
    if ((now_ms - last_telem_ms) >= onecore::TELEMETRY_PERIOD_MS) {
      last_telem_ms = now_ms;
      if (client_fd >= 0) {
        const onecore::TelemetrySnapshot snap = brain.snapshot(now_ms);
        const size_t tlen =
            onecore::formatTelemetry(resp_buf, sizeof(resp_buf), snap);
        if (tlen > 0) {
          (void)send(client_fd, resp_buf, tlen, MSG_NOSIGNAL);
        }
      }
    }

    usleep(2000);
  }

  if (client_fd >= 0) close(client_fd);
  close(srv_fd);
  return 0;
}
