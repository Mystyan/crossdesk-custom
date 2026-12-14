/*
 * Copyright (c) 2026 by DI JUNKUN, All Rights Reserved.
 */

#include "nat_behavior.h"

#include <openssl/rand.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>

#include "log.h"

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace minirtc {
namespace {

constexpr uint16_t kBindingRequest = 0x0001;
constexpr uint16_t kBindingSuccess = 0x0101;
constexpr uint32_t kMagicCookie = 0x2112A442u;
constexpr uint16_t kAttrMappedAddress = 0x0001;
constexpr uint16_t kAttrChangeRequest = 0x0003;
constexpr uint16_t kAttrChangedAddress = 0x0005;
constexpr uint16_t kAttrXorMappedAddress = 0x0020;
constexpr uint16_t kAttrOtherAddress = 0x802C;
constexpr size_t kHeaderSize = 20;
constexpr uint32_t kChangeIp = 0x04;
constexpr uint32_t kChangePort = 0x02;
constexpr int kProbeTimeoutMs = 500;
constexpr int kFilteringTimeoutMs = 700;
constexpr size_t kMaxDestinations = 6;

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
#else
using SocketHandle = int;
using SocketLength = socklen_t;
constexpr SocketHandle kInvalidSocket = -1;
bool EnsureSockets() { return true; }
void CloseSocket(SocketHandle socket) {
  if (socket != kInvalidSocket) ::close(socket);
}
#endif

void Put16(uint8_t* out, uint16_t value) {
  out[0] = static_cast<uint8_t>(value >> 8);
  out[1] = static_cast<uint8_t>(value);
}
void Put32(uint8_t* out, uint32_t value) {
  Put16(out, static_cast<uint16_t>(value >> 16));
  Put16(out + 2, static_cast<uint16_t>(value));
}
uint16_t Get16(const uint8_t* data) {
  return static_cast<uint16_t>((static_cast<uint16_t>(data[0]) << 8) | data[1]);
}
uint32_t Get32(const uint8_t* data) {
  return (static_cast<uint32_t>(Get16(data)) << 16) | Get16(data + 2);
}

size_t BuildBindingRequest(uint8_t* out, size_t capacity,
                           const uint8_t transaction[12], uint32_t change_flags) {
  const size_t body = change_flags ? 8 : 0;
  if (!out || capacity < kHeaderSize + body) return 0;
  std::memset(out, 0, kHeaderSize + body);
  Put16(out, kBindingRequest);
  Put16(out + 2, static_cast<uint16_t>(body));
  Put32(out + 4, kMagicCookie);
  std::memcpy(out + 8, transaction, 12);
  if (change_flags) {
    Put16(out + kHeaderSize, kAttrChangeRequest);
    Put16(out + kHeaderSize + 2, 4);
    Put32(out + kHeaderSize + 4, change_flags);
  }
  return kHeaderSize + body;
}

bool DecodeIpv4(const uint8_t* value, size_t length, bool xored,
                const uint8_t transaction[12], std::string& ip,
                uint16_t& port) {
  if (length < 8 || value[0] != 0 || value[1] != 0x01) return false;
  port = Get16(value + 2);
  if (xored) port ^= static_cast<uint16_t>(kMagicCookie >> 16);
  if (!port) return false;
  uint8_t address[4];
  const uint8_t cookie[4] = {0x21, 0x12, 0xA4, 0x42};
  for (size_t i = 0; i < 4; ++i)
    address[i] = static_cast<uint8_t>(value[4 + i] ^ (xored ? cookie[i] : 0));
  if ((address[0] | address[1] | address[2] | address[3]) == 0 ||
      address[0] >= 224)
    return false;
  char text[32];
  std::snprintf(text, sizeof(text), "%u.%u.%u.%u", address[0], address[1],
                address[2], address[3]);
  ip = text;
  return true;
}

struct BindingResponse {
  bool mapped = false;
  bool has_alternate = false;
  std::string mapped_ip;
  uint16_t mapped_port = 0;
};

bool ParseBindingResponse(const uint8_t* data, size_t size,
                          const uint8_t transaction[12],
                          BindingResponse& response) {
  if (!data || size < kHeaderSize) return false;
  if (Get16(data) != kBindingSuccess || Get32(data + 4) != kMagicCookie)
    return false;
  if (std::memcmp(data + 8, transaction, 12) != 0) return false;
  const size_t body = Get16(data + 2);
  if ((body & 3) || body + kHeaderSize > size) return false;
  bool plain_mapped = false;
  size_t offset = kHeaderSize;
  while (offset + 4 <= kHeaderSize + body) {
    const uint16_t type = Get16(data + offset);
    const size_t length = Get16(data + offset + 2);
    const uint8_t* value = data + offset + 4;
    if (offset + 4 + length > kHeaderSize + body) break;
    if (type == kAttrXorMappedAddress && !response.mapped) {
      response.mapped =
          DecodeIpv4(value, length, true, transaction, response.mapped_ip,
                     response.mapped_port);
    } else if (type == kAttrMappedAddress && !plain_mapped) {
      std::string ip;
      uint16_t port = 0;
      plain_mapped = DecodeIpv4(value, length, false, transaction, ip, port);
      if (plain_mapped && !response.mapped) {
        response.mapped = true;
        response.mapped_ip = std::move(ip);
        response.mapped_port = port;
      }
    } else if ((type == kAttrOtherAddress || type == kAttrChangedAddress) &&
               !response.has_alternate) {
      std::string ip;
      uint16_t port = 0;
      response.has_alternate =
          DecodeIpv4(value, length, false, transaction, ip, port);
    }
    offset += 4 + ((length + 3) & ~static_cast<size_t>(3));
  }
  return response.mapped;
}

bool ResolveEndpoint(const NatProbeEndpoint& endpoint,
                     sockaddr_in& address, std::string& ip) {
  addrinfo hints{};
  hints.ai_family = AF_INET;
  hints.ai_socktype = SOCK_DGRAM;
  addrinfo* result = nullptr;
  const std::string port = std::to_string(endpoint.port);
  if (getaddrinfo(endpoint.host.c_str(), port.c_str(), &hints, &result) != 0 ||
      !result)
    return false;
  bool ok = false;
  for (addrinfo* entry = result; entry; entry = entry->ai_next) {
    if (entry->ai_family != AF_INET || entry->ai_addrlen < sizeof(sockaddr_in))
      continue;
    std::memcpy(&address, entry->ai_addr, sizeof(sockaddr_in));
    char text[INET_ADDRSTRLEN] = {};
    if (inet_ntop(AF_INET, &address.sin_addr, text, sizeof(text))) {
      ip = text;
      ok = true;
      break;
    }
  }
  freeaddrinfo(result);
  return ok;
}

std::string LocalIpv4For(const sockaddr_in& destination) {
  const SocketHandle socket = ::socket(AF_INET, SOCK_DGRAM, 0);
  if (socket == kInvalidSocket) return {};
  std::string ip;
  if (::connect(socket, reinterpret_cast<const sockaddr*>(&destination),
                sizeof(destination)) == 0) {
    sockaddr_in local{};
    SocketLength length = sizeof(local);
    if (getsockname(socket, reinterpret_cast<sockaddr*>(&local), &length) == 0) {
      char text[INET_ADDRSTRLEN] = {};
      if (inet_ntop(AF_INET, &local.sin_addr, text, sizeof(text))) ip = text;
    }
  }
  CloseSocket(socket);
  return ip;
}

bool WaitReadable(SocketHandle socket, int64_t deadline_ms,
                  const std::atomic<bool>& stop) {
  while (!stop.load(std::memory_order_relaxed)) {
    const int64_t now = std::chrono::duration_cast<std::chrono::milliseconds>(
                            std::chrono::steady_clock::now().time_since_epoch())
                            .count();
    if (now >= deadline_ms) return false;
    const int64_t remaining = std::min<int64_t>(deadline_ms - now, 100);
    fd_set read_set;
    FD_ZERO(&read_set);
    FD_SET(socket, &read_set);
    timeval timeout{};
    timeout.tv_sec = static_cast<long>(remaining / 1000);
    timeout.tv_usec = static_cast<long>((remaining % 1000) * 1000);
#ifdef _WIN32
    const int ready = select(0, &read_set, nullptr, nullptr, &timeout);
#else
    const int ready = select(socket + 1, &read_set, nullptr, nullptr, &timeout);
#endif
    if (ready > 0 && FD_ISSET(socket, &read_set)) return true;
  }
  return false;
}

bool SendBinding(SocketHandle socket, const sockaddr_in& server,
                 uint32_t change_flags, int timeout_ms,
                 const std::atomic<bool>& stop, BindingResponse& response) {
  uint8_t transaction[12];
  if (RAND_bytes(transaction, sizeof(transaction)) != 1) return false;
  uint8_t request[kHeaderSize + 8];
  const size_t size =
      BuildBindingRequest(request, sizeof(request), transaction, change_flags);
  if (!size) return false;
  const int sent = static_cast<int>(sendto(
      socket, reinterpret_cast<const char*>(request), static_cast<int>(size), 0,
      reinterpret_cast<const sockaddr*>(&server), sizeof(server)));
  if (sent != static_cast<int>(size)) return false;
  const int64_t deadline =
      std::chrono::duration_cast<std::chrono::milliseconds>(
          std::chrono::steady_clock::now().time_since_epoch())
          .count() +
      timeout_ms;
  while (WaitReadable(socket, deadline, stop)) {
    uint8_t buffer[1500];
    sockaddr_in from{};
    SocketLength from_length = sizeof(from);
    const int received = static_cast<int>(
        recvfrom(socket, reinterpret_cast<char*>(buffer), sizeof(buffer), 0,
                 reinterpret_cast<sockaddr*>(&from), &from_length));
    if (received <= 0) continue;
    BindingResponse candidate;
    ParseBindingResponse(buffer, static_cast<size_t>(received), transaction,
                         candidate);
    // Any response for this transaction proves the filtering behavior even
    // when the mapped address attribute itself is malformed.
    response = std::move(candidate);
    return true;
  }
  return false;
}

}  // namespace

NatBehaviorProbe::NatBehaviorProbe(std::vector<NatProbeEndpoint> endpoints)
    : endpoints_(std::move(endpoints)) {}

NatBehaviorProbe::~NatBehaviorProbe() { Stop(); }

void NatBehaviorProbe::Start() {
  bool expected = false;
  if (!started_.compare_exchange_strong(expected, true)) return;
  thread_ = std::thread([this] { Run(); });
}

void NatBehaviorProbe::Stop() {
  stop_.store(true, std::memory_order_relaxed);
  if (thread_.joinable()) thread_.join();
}

NatBehavior NatBehaviorProbe::Result() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return result_;
}

void NatBehaviorProbe::Store(NatBehavior result) {
  std::lock_guard<std::mutex> lock(mutex_);
  result_ = std::move(result);
  finished_.store(true, std::memory_order_release);
}

void NatBehaviorProbe::Run() {
  NatBehavior result;
  if (!EnsureSockets() || endpoints_.empty()) {
    Store(result);
    return;
  }
  std::vector<std::pair<sockaddr_in, std::string>> destinations;
  for (const auto& endpoint : endpoints_) {
    if (destinations.size() >= kMaxDestinations) break;
    sockaddr_in address{};
    std::string ip;
    if (!ResolveEndpoint(endpoint, address, ip)) continue;
    const bool duplicate = std::any_of(
        destinations.begin(), destinations.end(), [&](const auto& existing) {
          return existing.second == ip &&
                 ntohs(existing.first.sin_port) == endpoint.port;
        });
    if (!duplicate) destinations.emplace_back(address, ip);
  }
  if (destinations.empty()) {
    Store(result);
    return;
  }
  const SocketHandle socket = ::socket(AF_INET, SOCK_DGRAM, 0);
  if (socket == kInvalidSocket) {
    Store(result);
    return;
  }
  sockaddr_in local{};
  SocketLength local_length = sizeof(local);
  local.sin_family = AF_INET;
  local.sin_addr.s_addr = htonl(INADDR_ANY);
  if (::bind(socket, reinterpret_cast<const sockaddr*>(&local), sizeof(local)) !=
          0 ||
      getsockname(socket, reinterpret_cast<sockaddr*>(&local), &local_length) !=
          0) {
    CloseSocket(socket);
    Store(result);
    return;
  }
  const std::string local_ip = LocalIpv4For(destinations.front().first);
  std::vector<NatMappingObservation> observations;
  for (const auto& destination : destinations) {
    if (stop_.load(std::memory_order_relaxed)) break;
    BindingResponse response;
    if (!SendBinding(socket, destination.first, 0, kProbeTimeoutMs, stop_,
                     response))
      continue;
    if (!response.mapped) continue;
    observations.push_back({destination.second,
                            ntohs(destination.first.sin_port),
                            response.mapped_ip, response.mapped_port});
  }
  std::string filtering = "unknown";
  if (!observations.empty() && !stop_.load(std::memory_order_relaxed)) {
    const sockaddr_in* probe_address = &destinations.front().first;
    for (const auto& destination : destinations) {
      const uint16_t port = ntohs(destination.first.sin_port);
      const bool answered = std::any_of(
          observations.begin(), observations.end(), [&](const auto& sample) {
            return sample.server_ip == destination.second &&
                   sample.server_port == port;
          });
      if (answered) {
        probe_address = &destination.first;
        break;
      }
    }
    BindingResponse response;
    // Only a server advertising an alternate address can answer RFC 5780
    // CHANGE-REQUEST probes; otherwise leave filtering unmeasured.
    BindingResponse capability;
    if (SendBinding(socket, *probe_address, 0, kProbeTimeoutMs, stop_,
                    capability) &&
        capability.has_alternate) {
      if (SendBinding(socket, *probe_address, kChangeIp | kChangePort,
                      kFilteringTimeoutMs, stop_, response)) {
        filtering = "endpoint-independent";
      } else if (SendBinding(socket, *probe_address, kChangePort,
                             kFilteringTimeoutMs, stop_, response)) {
        filtering = "address-dependent";
      } else {
        filtering = "address-port-dependent";
      }
    }
  }
  CloseSocket(socket);
  result = ClassifyNatBehavior(observations, filtering, local_ip,
                               ntohs(local.sin_port));
  LOG_INFO(
      "NAT behavior: level={} mapping={} filtering={} samples={} mapped={}:{}",
      result.level, result.mapping, result.filtering, result.samples,
      result.mapped_ip, result.mapped_port);
  Store(std::move(result));
}

}  // namespace minirtc
