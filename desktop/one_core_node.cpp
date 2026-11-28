#ifdef _WIN32
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <winsock2.h>
#  include <ws2tcpip.h>
using SocketFd = SOCKET;
constexpr SocketFd kInvalidSocket = INVALID_SOCKET;
#else
#  include <arpa/inet.h>
#  include <fcntl.h>
#  include <netinet/in.h>
#  include <netinet/tcp.h>
#  include <sys/socket.h>
#  include <unistd.h>
using SocketFd = int;
constexpr SocketFd kInvalidSocket = -1;
#endif

#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <thread>

#include "one_core_brain.h"
#include "one_core_config.h"
#include "protocol.h"

/* ============================================================================
   Cross-Platform Desktop Node — Linux & Windows (desktop/one_core_node.cpp)
   Runs the exact portable C++17 OneCoreBrain over TCP (Winsock2 on Windows,
   POSIX sockets on Linux), supporting portable Brain Capsule boot/save
   (--capsule-in / --capsule-out) and Gate D simulator fault injection.
   ============================================================================ */

namespace {

volatile sig_atomic_t g_running = 1;
void handleSignal(int) { g_running = 0; }

void closeSocket(SocketFd s) {
  if (s == kInvalidSocket) return;
#ifdef _WIN32
  closesocket(s);
#else
  close(s);
#endif
}

void setNonBlocking(SocketFd s) {
#ifdef _WIN32
  u_long mode = 1;
  ioctlsocket(s, FIONBIO, &mode);
#else
  const int flags = fcntl(s, F_GETFL, 0);
  if (flags >= 0) fcntl(s, F_SETFL, flags | O_NONBLOCK);
#endif
}

void sendAll(SocketFd s, const char* data, size_t len) {
#ifdef _WIN32
  (void)send(s, data, static_cast<int>(len), 0);
#else
  (void)send(s, data, len, MSG_NOSIGNAL);
#endif
}

uint32_t monotonicMs() {
  using namespace std::chrono;
  static const auto start = steady_clock::now();
  return static_cast<uint32_t>(
      duration_cast<milliseconds>(steady_clock::now() - start).count());
}

class CapsuleFilePersistence : public onecore::PersistenceBackend {
 public:
  explicit CapsuleFilePersistence(const std::string& path) : path_(path) {}

  bool save(const onecore::PersistedBrainState& state) override {
    if (path_.empty()) return false;
    char buf[onecore::MAX_FRAME_LEN + 16];
    const size_t n = onecore::encodeBrainCapsule(state, buf, sizeof(buf));
    if (n == 0) return false;
    std::ofstream ofs(path_, std::ios::binary | std::ios::trunc);
    if (!ofs) return false;
    ofs.write(buf, static_cast<std::streamsize>(n));
    return ofs.good();
  }

  bool load(onecore::PersistedBrainState& out_state) override {
    if (path_.empty()) return false;
    std::ifstream ifs(path_, std::ios::binary);
    if (!ifs) return false;
    std::string content((std::istreambuf_iterator<char>(ifs)),
                        std::istreambuf_iterator<char>());
    return onecore::decodeBrainCapsule(content.c_str(), content.size(),
                                       out_state);
  }

 private:
  std::string path_;
};

}  // namespace

int main(int argc, char** argv) {
  uint16_t port = onecore::TCP_CONTROL_PORT;
  std::string capsule_in;
  std::string capsule_out;

  for (int i = 1; i < argc; ++i) {
    if (std::strcmp(argv[i], "--port") == 0 && i + 1 < argc) {
      port = static_cast<uint16_t>(std::atoi(argv[++i]));
    } else if (std::strcmp(argv[i], "--capsule-in") == 0 && i + 1 < argc) {
      capsule_in = argv[++i];
    } else if (std::strcmp(argv[i], "--capsule-out") == 0 && i + 1 < argc) {
      capsule_out = argv[++i];
    }
  }

  std::signal(SIGINT, handleSignal);
  std::signal(SIGTERM, handleSignal);
#ifndef _WIN32
  std::signal(SIGPIPE, SIG_IGN);
#else
  WSADATA wsa{};
  if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
    std::fprintf(stderr, "WSAStartup failed\n");
    return 1;
  }
#endif

  const SocketFd srv_fd = socket(AF_INET, SOCK_STREAM, 0);
  if (srv_fd == kInvalidSocket) {
    std::fprintf(stderr, "socket creation failed\n");
    return 1;
  }

  int opt = 1;
  setsockopt(srv_fd, SOL_SOCKET, SO_REUSEADDR,
             reinterpret_cast<const char*>(&opt), sizeof(opt));

  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_addr.s_addr = htonl(INADDR_ANY);
  addr.sin_port = htons(port);

  if (bind(srv_fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0 ||
      listen(srv_fd, 4) != 0) {
    std::fprintf(stderr, "bind/listen failed on port %u\n",
                 static_cast<unsigned>(port));
    closeSocket(srv_fd);
    return 1;
  }
  setNonBlocking(srv_fd);

  CapsuleFilePersistence store(capsule_out);
  onecore::OneCoreBrain brain;
  brain.init(monotonicMs(), capsule_out.empty() ? nullptr : &store);

  if (!capsule_in.empty()) {
    std::ifstream ifs(capsule_in, std::ios::binary);
    if (ifs) {
      std::string content((std::istreambuf_iterator<char>(ifs)),
                          std::istreambuf_iterator<char>());
      const bool loaded =
          brain.importCapsule(content.c_str(), content.size(), monotonicMs());
      std::printf("[one_core_node] capsule-in %s: %s (gen=%u, stage=%s)\n",
                  capsule_in.c_str(), loaded ? "LOADED" : "REJECTED",
                  static_cast<unsigned>(brain.growth().generation),
                  onecore::stageToString(brain.growth().stage));
    }
  }

  onecore::SensorRaw plant;
  plant.distance_cm = 65.0f;
  plant.ir_left = 0.15f;
  plant.ir_right = 0.15f;
  plant.aux = 0.10f;
  plant.battery_v = 7.60f;
  plant.distance_valid = true;

  std::printf("[one_core_node] listening on 0.0.0.0:%u (platform=%s, fw=%s, proto=v%u)\n",
              static_cast<unsigned>(port), onecore::PLATFORM_NAME,
              onecore::FW_VERSION, static_cast<unsigned>(onecore::PROTO_VERSION));
  std::fflush(stdout);

  SocketFd client_fd = kInvalidSocket;
  std::string rx_buf;
  char resp_buf[onecore::MAX_FRAME_LEN + 32];

  uint32_t last_tick_ms = monotonicMs();
  uint32_t last_telem_ms = last_tick_ms;

  while (g_running) {
    const uint32_t now_ms = monotonicMs();

    const SocketFd incoming = accept(srv_fd, nullptr, nullptr);
    if (incoming != kInvalidSocket) {
      if (client_fd != kInvalidSocket) closeSocket(client_fd);
      client_fd = incoming;
      int nodelay = 1;
      setsockopt(client_fd, IPPROTO_TCP, TCP_NODELAY,
                 reinterpret_cast<const char*>(&nodelay), sizeof(nodelay));
      setNonBlocking(client_fd);
      rx_buf.clear();
    }

    if (client_fd != kInvalidSocket) {
      char chunk[1024];
      const int n = recv(client_fd, chunk, sizeof(chunk), 0);
      if (n > 0) {
        rx_buf.append(chunk, static_cast<size_t>(n));
        size_t pos = 0;
        while ((pos = rx_buf.find('\n')) != std::string::npos) {
          std::string line = rx_buf.substr(0, pos + 1);
          rx_buf.erase(0, pos + 1);

          if (line.rfind("SIM_BATT ", 0) == 0) {
            plant.battery_v = std::strtof(line.c_str() + 9, nullptr);
            continue;
          }
          if (line.rfind("SIM_SENSOR ", 0) == 0) {
            float d = 65.0f, il = 0.15f, ir = 0.15f, ax = 0.10f;
            if (std::sscanf(line.c_str() + 11, "%f %f %f %f", &d, &il, &ir,
                            &ax) == 4) {
              plant.distance_cm = d;
              plant.ir_left = il;
              plant.ir_right = ir;
              plant.aux = ax;
            }
            continue;
          }

          const size_t rlen = brain.handleFrame(
              line.c_str(), line.size(), now_ms, resp_buf, sizeof(resp_buf));
          if (rlen > 0) {
            sendAll(client_fd, resp_buf, rlen);
          }
        }
        if (rx_buf.size() > onecore::MAX_FRAME_LEN * 2) {
          rx_buf.clear();
        }
      } else if (n == 0) {
        closeSocket(client_fd);
        client_fd = kInvalidSocket;
        rx_buf.clear();
      }
    }

    if ((now_ms - last_tick_ms) >= onecore::CONTROL_PERIOD_MS) {
      last_tick_ms = now_ms;
      (void)brain.tick(now_ms, plant);
    }

    if ((now_ms - last_telem_ms) >= onecore::TELEMETRY_PERIOD_MS) {
      last_telem_ms = now_ms;
      if (client_fd != kInvalidSocket) {
        const onecore::TelemetrySnapshot snap = brain.snapshot(now_ms);
        const size_t tlen =
            onecore::formatTelemetry(resp_buf, sizeof(resp_buf), snap);
        if (tlen > 0) {
          sendAll(client_fd, resp_buf, tlen);
        }
      }
    }

    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }

  closeSocket(client_fd);
  closeSocket(srv_fd);
#ifdef _WIN32
  WSACleanup();
#endif
  return 0;
}
