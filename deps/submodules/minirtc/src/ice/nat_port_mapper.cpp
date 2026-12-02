/*
 * Copyright (c) 2026 by DI JUNKUN, All Rights Reserved.
 */

#include "nat_port_mapper.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <random>
#include <utility>
#include <vector>

#include "log.h"

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#endif

namespace minirtc {
namespace {

constexpr uint16_t kGatewayMappingPort = 5351;
constexpr uint32_t kRequestedLifetimeSeconds = 3600;
constexpr int kResponseTimeoutMs = 250;

#ifdef _WIN32
using SocketHandle = SOCKET;
using SocketLength = int;
constexpr SocketHandle kInvalidSocket = INVALID_SOCKET;
bool EnsureSockets() {
  static const bool ready = [] {
    WSADATA data{};
    return WSAStartup(MAKEWORD(2, 2), &data) == 0;
  }();
  return ready;
}
void CloseSocket(SocketHandle socket) {
  if (socket != kInvalidSocket) closesocket(socket);
}
void SetReceiveTimeout(SocketHandle socket, int milliseconds) {
  DWORD timeout = static_cast<DWORD>(milliseconds);
  setsockopt(socket, SOL_SOCKET, SO_RCVTIMEO,
             reinterpret_cast<const char*>(&timeout), sizeof(timeout));
}
#else
using SocketHandle = int;
using SocketLength = socklen_t;
constexpr SocketHandle kInvalidSocket = -1;
bool EnsureSockets() { return true; }
void CloseSocket(SocketHandle socket) {
  if (socket != kInvalidSocket) close(socket);
}
void SetReceiveTimeout(SocketHandle socket, int milliseconds) {
  timeval timeout{};
  timeout.tv_sec = milliseconds / 1000;
  timeout.tv_usec = (milliseconds % 1000) * 1000;
  setsockopt(socket, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
}
#endif

void Write16(uint8_t* output, uint16_t value) {
  output[0] = static_cast<uint8_t>(value >> 8);
  output[1] = static_cast<uint8_t>(value);
}

void Write32(uint8_t* output, uint32_t value) {
  output[0] = static_cast<uint8_t>(value >> 24);
  output[1] = static_cast<uint8_t>(value >> 16);
  output[2] = static_cast<uint8_t>(value >> 8);
  output[3] = static_cast<uint8_t>(value);
}

uint16_t Read16(const uint8_t* input) {
  return static_cast<uint16_t>((static_cast<uint16_t>(input[0]) << 8) |
                               input[1]);
}

uint32_t Read32(const uint8_t* input) {
  return (static_cast<uint32_t>(input[0]) << 24) |
         (static_cast<uint32_t>(input[1]) << 16) |
         (static_cast<uint32_t>(input[2]) << 8) | input[3];
}

bool DiscoverDefaultGateway(std::string& gateway) {
#if defined(_WIN32)
  MIB_IPFORWARDROW route{};
  if (GetBestRoute(0, 0, &route) != NO_ERROR) return false;
  in_addr address{};
  address.S_un.S_addr = route.dwForwardNextHop;
  char text[INET_ADDRSTRLEN]{};
  if (!inet_ntop(AF_INET, &address, text, sizeof(text))) return false;
  gateway = text;
  return true;
#elif defined(__APPLE__)
  FILE* pipe = popen("route -n get default 2>/dev/null", "r");
  if (!pipe) return false;
  char line[256]{};
  bool found = false;
  while (fgets(line, sizeof(line), pipe)) {
    char value[64]{};
    if (std::sscanf(line, " gateway: %63s", value) == 1) {
      gateway = value;
      found = true;
      break;
    }
  }
  pclose(pipe);
  return found;
#elif defined(__linux__) && !defined(__ANDROID__) && !defined(__OHOS__)
  FILE* file = fopen("/proc/net/route", "r");
  if (!file) return false;
  char line[256]{};
  // Skip the header row.
  if (!fgets(line, sizeof(line), file)) {
    fclose(file);
    return false;
  }
  bool found = false;
  while (fgets(line, sizeof(line), file)) {
    char interface[32]{};
    unsigned long destination = 0, route_gateway = 0;
    if (std::sscanf(line, "%31s %lx %lx", interface, &destination,
                    &route_gateway) != 3 ||
        destination != 0 || route_gateway == 0)
      continue;
    in_addr address{};
    address.s_addr = static_cast<in_addr_t>(route_gateway);
    char text[INET_ADDRSTRLEN]{};
    if (!inet_ntop(AF_INET, &address, text, sizeof(text))) continue;
    gateway = text;
    found = true;
    break;
  }
  fclose(file);
  return found;
#else
  (void)gateway;
  return false;
#endif
}

bool Exchange(SocketHandle socket, const sockaddr_in& gateway,
              const uint8_t* request, size_t size,
              std::vector<uint8_t>& response) {
  const auto sent = sendto(socket, reinterpret_cast<const char*>(request),
                           static_cast<int>(size), 0,
                           reinterpret_cast<const sockaddr*>(&gateway),
                           sizeof(gateway));
  if (sent != static_cast<int>(size)) return false;
  sockaddr_in source{};
  SocketLength source_size = sizeof(source);
  const auto received =
      recvfrom(socket, reinterpret_cast<char*>(response.data()),
               static_cast<int>(response.size()), 0,
               reinterpret_cast<sockaddr*>(&source), &source_size);
  if (received <= 0) return false;
  if (source.sin_addr.s_addr != gateway.sin_addr.s_addr ||
      source.sin_port != gateway.sin_port)
    return false;
  response.resize(static_cast<size_t>(received));
  return true;
}

bool Ipv4ForSocket(const std::string& ip, in_addr& address) {
  return inet_pton(AF_INET, ip.c_str(), &address) == 1;
}

bool NatPmpPublicAddress(SocketHandle socket, const sockaddr_in& gateway,
                         std::string& public_ip) {
  const uint8_t request[2] = {0, 0};
  std::vector<uint8_t> response(64);
  if (!Exchange(socket, gateway, request, sizeof(request), response) ||
      response.size() < 12 || response[0] != 0 || response[1] != 128 ||
      Read16(response.data() + 2) != 0)
    return false;
  in_addr address{};
  std::memcpy(&address, response.data() + 8, sizeof(address));
  char text[INET_ADDRSTRLEN]{};
  if (!inet_ntop(AF_INET, &address, text, sizeof(text))) return false;
  public_ip = text;
  return public_ip != "0.0.0.0";
}

std::optional<MappedPortEndpoint> NatPmpMap(SocketHandle socket,
                                            const sockaddr_in& gateway,
                                            uint16_t local_port,
                                            uint16_t suggested_port,
                                            uint32_t lifetime,
                                            const std::string& public_ip,
                                            uint32_t* granted_lifetime) {
  uint8_t request[12]{};
  request[0] = 0;  // NAT-PMP version 0
  request[1] = 1;  // UDP mapping
  Write16(request + 4, local_port);
  Write16(request + 6, suggested_port);
  Write32(request + 8, lifetime);
  std::vector<uint8_t> response(64);
  if (!Exchange(socket, gateway, request, sizeof(request), response) ||
      response.size() < 16 || response[0] != 0 || response[1] != 129 ||
      Read16(response.data() + 2) != 0)
    return std::nullopt;
  const uint16_t mapped_port = Read16(response.data() + 10);
  if (!mapped_port || public_ip.empty()) return std::nullopt;
  if (granted_lifetime) *granted_lifetime = Read32(response.data() + 12);
  return MappedPortEndpoint{public_ip, mapped_port};
}

void FillIpv4Mapped(uint8_t* output, const std::string& ip) {
  std::memset(output, 0, 16);
  output[10] = 0xff;
  output[11] = 0xff;
  in_addr address{};
  if (Ipv4ForSocket(ip, address)) std::memcpy(output + 12, &address, 4);
}

std::string Ipv4From16(const uint8_t* input) {
  in_addr address{};
  std::memcpy(&address, input, 4);
  char text[INET_ADDRSTRLEN]{};
  if (!inet_ntop(AF_INET, &address, text, sizeof(text))) return {};
  return text;
}

std::string ExternalIpFromPcp(const uint8_t* input,
                              const std::string& fallback) {
  static const uint8_t zero[16]{};
  if (std::memcmp(input, zero, 16) == 0) return fallback;
  static const uint8_t mapped_prefix[12] = {0, 0, 0, 0, 0, 0,
                                            0, 0, 0, 0, 0xff, 0xff};
  if (std::memcmp(input, mapped_prefix, sizeof(mapped_prefix)) == 0)
    return Ipv4From16(input + 12);
  char text[INET6_ADDRSTRLEN]{};
  if (!inet_ntop(AF_INET6, input, text, sizeof(text))) return {};
  return text;
}

std::optional<MappedPortEndpoint> PcpMap(
    SocketHandle socket, const sockaddr_in& gateway,
    const std::string& local_ip, uint16_t local_port, uint16_t suggested_port,
    uint32_t lifetime, const std::array<uint8_t, 12>& nonce,
    const std::string& public_ip, uint32_t* granted_lifetime) {
  std::array<uint8_t, 60> request{};
  request[0] = 2;  // PCP version 2
  request[1] = 1;  // R=0, MAP opcode
  Write32(request.data() + 4, lifetime);
  FillIpv4Mapped(request.data() + 8, local_ip);
  std::memcpy(request.data() + 24, nonce.data(), nonce.size());
  request[36] = 17;  // UDP
  Write16(request.data() + 40, local_port);
  Write16(request.data() + 42, suggested_port);
  std::vector<uint8_t> response(128);
  if (!Exchange(socket, gateway, request.data(), request.size(), response) ||
      response.size() < 60 || response[0] != 2 || response[1] != 0x81 ||
      response[3] != 0)
    return std::nullopt;
  if (std::memcmp(response.data() + 24, nonce.data(), nonce.size()) != 0 ||
      response[36] != 17 || Read16(response.data() + 40) != local_port)
    return std::nullopt;
  const uint16_t mapped_port = Read16(response.data() + 42);
  const std::string external_ip =
      ExternalIpFromPcp(response.data() + 44, public_ip);
  if (!mapped_port || external_ip.empty()) return std::nullopt;
  if (granted_lifetime) *granted_lifetime = Read32(response.data() + 4);
  return MappedPortEndpoint{external_ip, mapped_port};
}

}  // namespace

bool NatPortMapper::PlatformSupported() {
#if defined(_WIN32) || (defined(__APPLE__) && !defined(MINIRTC_IOS)) || \
    (defined(__linux__) && !defined(__ANDROID__) && !defined(__OHOS__))
  return true;
#else
  return false;
#endif
}

NatPortMapper::NatPortMapper(std::string local_ip, uint16_t local_port)
    : local_ip_(std::move(local_ip)), local_port_(local_port) {}

NatPortMapper::~NatPortMapper() { Stop(); }

void NatPortMapper::Start(
    std::function<void(std::optional<MappedPortEndpoint>)> done) {
  if (thread_.joinable()) return;
  {
    std::lock_guard lock(mutex_);
    done_ = std::move(done);
    stop_ = false;
    notified_ = false;
  }
  thread_ = std::thread([this] { Run(); });
}

void NatPortMapper::Stop() {
  {
    std::lock_guard lock(mutex_);
    stop_ = true;
  }
  cv_.notify_all();
  if (!thread_.joinable()) return;
  if (thread_.get_id() == std::this_thread::get_id()) {
    thread_.detach();
    return;
  }
  thread_.join();
}

void NatPortMapper::Notify(std::optional<MappedPortEndpoint> endpoint) {
  std::function<void(std::optional<MappedPortEndpoint>)> callback;
  {
    std::lock_guard lock(mutex_);
    if (notified_) return;
    notified_ = true;
    callback = done_;
  }
  if (callback) callback(std::move(endpoint));
}

void NatPortMapper::Run() {
  const auto finish = [this] {
    Notify(std::nullopt);
  };
  if (!PlatformSupported() || local_ip_.empty() ||
      local_port_ == 0 || !EnsureSockets()) {
    finish();
    return;
  }

  std::string gateway_text;
  if (!DiscoverDefaultGateway(gateway_text)) {
    LOG_DEBUG("NAT port mapping: no default gateway");
    finish();
    return;
  }
  sockaddr_in gateway{};
  gateway.sin_family = AF_INET;
  gateway.sin_port = htons(kGatewayMappingPort);
  if (!Ipv4ForSocket(gateway_text, gateway.sin_addr)) {
    finish();
    return;
  }

  const auto handle = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
  if (handle == kInvalidSocket) {
    finish();
    return;
  }
  SetReceiveTimeout(handle, kResponseTimeoutMs);
  sockaddr_in local{};
  local.sin_family = AF_INET;
  local.sin_port = 0;
  if (!Ipv4ForSocket(local_ip_, local.sin_addr) ||
      bind(handle, reinterpret_cast<const sockaddr*>(&local),
           sizeof(local)) != 0) {
    CloseSocket(handle);
    finish();
    return;
  }

  std::string public_ip;
  NatPmpPublicAddress(handle, gateway, public_ip);

  enum class Protocol { None, NatPmp, Pcp } protocol = Protocol::None;
  std::array<uint8_t, 12> nonce{};
  {
    std::random_device device;
    for (auto& byte : nonce)
      byte = static_cast<uint8_t>(device() & 0xff);
  }
  uint32_t lifetime = kRequestedLifetimeSeconds;
  uint16_t suggested_port = 0;
  auto mapping = NatPmpMap(handle, gateway, local_port_, suggested_port,
                           kRequestedLifetimeSeconds, public_ip, &lifetime);
  if (mapping) {
    protocol = Protocol::NatPmp;
  } else {
    mapping = PcpMap(handle, gateway, local_ip_, local_port_, suggested_port,
                     kRequestedLifetimeSeconds, nonce, public_ip, &lifetime);
    if (mapping) protocol = Protocol::Pcp;
  }
  if (!mapping) {
    LOG_DEBUG("NAT port mapping: NAT-PMP and PCP unavailable for {}:{}",
              local_ip_, local_port_);
    CloseSocket(handle);
    finish();
    return;
  }

  LOG_INFO("NAT port mapping established [{}:{}] via {} for {}:{}",
           mapping->ip, mapping->port,
           protocol == Protocol::NatPmp ? "NAT-PMP" : "PCP", local_ip_,
           local_port_);
  Notify(*mapping);
  suggested_port = mapping->port;

  while (true) {
    {
      std::unique_lock lock(mutex_);
      const auto renew_after = std::chrono::seconds(
          std::clamp(lifetime / 2, uint32_t{60}, uint32_t{1800}));
      if (cv_.wait_for(lock, renew_after, [this] { return stop_; })) break;
    }
    std::optional<MappedPortEndpoint> renewed;
    uint32_t renewed_lifetime = lifetime;
    if (protocol == Protocol::NatPmp) {
      renewed = NatPmpMap(handle, gateway, local_port_, suggested_port,
                          kRequestedLifetimeSeconds, public_ip,
                          &renewed_lifetime);
    } else {
      renewed = PcpMap(handle, gateway, local_ip_, local_port_, suggested_port,
                       kRequestedLifetimeSeconds, nonce, public_ip,
                       &renewed_lifetime);
    }
    if (renewed) {
      mapping = renewed;
      lifetime = renewed_lifetime;
      suggested_port = mapping->port;
    } else {
      LOG_DEBUG("NAT port mapping renewal failed for {}:{}", local_ip_,
                local_port_);
      std::unique_lock lock(mutex_);
      if (cv_.wait_for(lock, std::chrono::seconds(30),
                       [this] { return stop_; }))
        break;
    }
  }

  // Best-effort release so a later session can reuse the port immediately.
  if (protocol == Protocol::NatPmp) {
    NatPmpMap(handle, gateway, local_port_, mapping->port, 0, public_ip,
              nullptr);
  } else {
    PcpMap(handle, gateway, local_ip_, local_port_, mapping->port, 0, nonce,
           public_ip, nullptr);
  }
  CloseSocket(handle);
}

}  // namespace minirtc
