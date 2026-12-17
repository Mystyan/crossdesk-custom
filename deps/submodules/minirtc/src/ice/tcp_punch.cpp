/*
 * Copyright (c) 2026 by DI JUNKUN, All Rights Reserved.
 */

#include "tcp_punch.h"

#include <openssl/rand.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <thread>
#include <vector>

#include "log.h"

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace minirtc {
namespace {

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
int LastSocketError() { return WSAGetLastError(); }
bool WouldBlock(int error) {
  return error == WSAEWOULDBLOCK || error == WSAEINPROGRESS ||
         error == WSAEALREADY;
}
#else
using SocketHandle = int;
using SocketLength = socklen_t;
constexpr SocketHandle kInvalidSocket = -1;
bool EnsureSockets() { return true; }
void CloseSocket(SocketHandle socket) {
  if (socket != kInvalidSocket) ::close(socket);
}
int LastSocketError() { return errno; }
bool WouldBlock(int error) {
  return error == EINPROGRESS || error == EALREADY || error == EAGAIN;
}
#endif

int64_t NowMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

bool ResolveIpv4(const std::string& host, uint16_t port, sockaddr_in& address,
                 std::string& ip) {
  addrinfo hints{};
  hints.ai_family = AF_INET;
  hints.ai_socktype = SOCK_STREAM;
  addrinfo* result = nullptr;
  const std::string service = std::to_string(port);
  if (getaddrinfo(host.c_str(), service.c_str(), &hints, &result) != 0 ||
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

bool SetNonBlocking(SocketHandle socket) {
#ifdef _WIN32
  u_long mode = 1;
  return ioctlsocket(socket, FIONBIO, &mode) == 0;
#else
  const int flags = fcntl(socket, F_GETFL, 0);
  return flags >= 0 && fcntl(socket, F_SETFL, flags | O_NONBLOCK) == 0;
#endif
}

bool WaitSocket(SocketHandle socket, bool writable, int64_t deadline_ms) {
  while (true) {
    const int64_t remaining = deadline_ms - NowMs();
    if (remaining <= 0) return false;
    fd_set set;
    FD_ZERO(&set);
    FD_SET(socket, &set);
    timeval timeout{};
    timeout.tv_sec = static_cast<long>(remaining / 1000);
    timeout.tv_usec = static_cast<long>((remaining % 1000) * 1000);
#ifdef _WIN32
    const int ready = select(0, writable ? nullptr : &set,
                             writable ? &set : nullptr, nullptr, &timeout);
#else
    const int ready = select(socket + 1, writable ? nullptr : &set,
                             writable ? &set : nullptr, nullptr, &timeout);
#endif
    if (ready > 0 && FD_ISSET(socket, &set)) return true;
    if (ready < 0) {
      const int error = LastSocketError();
#ifdef _WIN32
      if (error != WSAEINTR) return false;
#else
      if (error != EINTR) return false;
#endif
    }
  }
}

bool ConnectWithTimeout(SocketHandle socket, const sockaddr_in& remote,
                        int timeout_ms) {
  if (!SetNonBlocking(socket)) return false;
  const int result =
      ::connect(socket, reinterpret_cast<const sockaddr*>(&remote),
                sizeof(remote));
  if (result == 0) return true;
  const int error = LastSocketError();
  if (!WouldBlock(error)) return false;
  if (!WaitSocket(socket, true, NowMs() + timeout_ms)) return false;
  int socket_error = 0;
  SocketLength length = sizeof(socket_error);
  if (getsockopt(socket, SOL_SOCKET, SO_ERROR,
                 reinterpret_cast<char*>(&socket_error), &length) != 0)
    return false;
  return socket_error == 0;
}

bool BindLocal(SocketHandle socket, const TcpPunchEndpoint& local) {
  sockaddr_in address{};
  address.sin_family = AF_INET;
  address.sin_port = htons(local.port);
  if (inet_pton(AF_INET, local.ip.c_str(), &address.sin_addr) != 1) return false;
  const int reuse = 1;
  if (setsockopt(socket, SOL_SOCKET, SO_REUSEADDR,
                 reinterpret_cast<const char*>(&reuse), sizeof(reuse)) != 0)
    return false;
#ifdef SO_REUSEPORT
  // A listener and a connector share the advertised local port. Kernels that
  // support SO_REUSEPORT require it on both sockets; others ignore the option.
  setsockopt(socket, SOL_SOCKET, SO_REUSEPORT,
             reinterpret_cast<const char*>(&reuse), sizeof(reuse));
#endif
  return ::bind(socket, reinterpret_cast<const sockaddr*>(&address),
                sizeof(address)) == 0;
}

bool ReadExact(SocketHandle socket, uint8_t* buffer, size_t size,
               int64_t deadline_ms) {
  size_t done = 0;
  while (done < size) {
    if (!WaitSocket(socket, false, deadline_ms)) return false;
    const int received = static_cast<int>(
        recv(socket, reinterpret_cast<char*>(buffer + done),
             static_cast<int>(size - done), 0));
    if (received <= 0) return false;
    done += static_cast<size_t>(received);
  }
  return true;
}

}  // namespace

bool TcpPunchAttempt(const TcpPunchEndpoint& local,
                     const TcpPunchEndpoint& remote, int timeout_ms,
                     TcpPunchResult& result) {
  result = {};
  result.local_ip = local.ip;
  result.local_port = local.port;
  result.remote_ip = remote.ip;
  result.remote_port = remote.port;
  if (!EnsureSockets() || local.port == 0 || remote.port == 0 ||
      local.ip.empty() || remote.ip.empty())
    return false;
  sockaddr_in destination{};
  std::string resolved;
  if (!ResolveIpv4(remote.ip, remote.port, destination, resolved)) return false;
  const int attempts = 3;
  const int attempt_timeout = std::max(100, timeout_ms / attempts);
  for (int attempt = 1; attempt <= attempts; ++attempt) {
    result.attempts = attempt;
    const SocketHandle listener = ::socket(AF_INET, SOCK_STREAM, 0);
    const SocketHandle connector = ::socket(AF_INET, SOCK_STREAM, 0);
    if (listener == kInvalidSocket || connector == kInvalidSocket) {
      CloseSocket(listener);
      CloseSocket(connector);
      return false;
    }
    // The listener accepts a peer SYN arriving on the advertised mapping;
    // the connector opens the local mapping toward the peer. Both bind the
    // same local port so either direction can complete the handshake.
    const bool ready = BindLocal(listener, local) && listen(listener, 1) == 0 &&
                       BindLocal(connector, local) &&
                       SetNonBlocking(listener) && SetNonBlocking(connector);
    if (!ready) {
      result.error = LastSocketError();
#ifdef TCP_PUNCH_TRACE
      std::fprintf(stderr, "punch ready failed attempt=%d err=%d\n", attempt,
                   result.error);
#endif
      CloseSocket(listener);
      CloseSocket(connector);
      if (attempt < attempts)
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
      continue;
    }
    const int rc = ::connect(connector, reinterpret_cast<const sockaddr*>(&destination),
                             sizeof(destination));
    bool connected = rc == 0;
    const int connect_error = rc == 0 ? 0 : LastSocketError();
    const bool connecting = rc == 0 || WouldBlock(connect_error);
#ifdef TCP_PUNCH_TRACE
    std::fprintf(stderr, "punch attempt=%d connect rc=%d err=%d connecting=%d\n",
                 attempt, rc, connect_error, connecting ? 1 : 0);
#endif
    const int64_t deadline = NowMs() + attempt_timeout;
    while (!connected && connecting && NowMs() < deadline) {
      fd_set read_set;
      fd_set write_set;
      FD_ZERO(&read_set);
      FD_ZERO(&write_set);
      FD_SET(listener, &read_set);
      FD_SET(connector, &write_set);
      timeval timeout{};
      const int64_t remaining = std::max<int64_t>(deadline - NowMs(), 1);
      timeout.tv_sec = static_cast<long>(remaining / 1000);
      timeout.tv_usec = static_cast<long>((remaining % 1000) * 1000);
#ifdef _WIN32
      const int ready_fds =
          select(0, &read_set, &write_set, nullptr, &timeout);
#else
      const int ready_fds = select(
          static_cast<int>(std::max(listener, connector)) + 1, &read_set,
          &write_set, nullptr, &timeout);
#endif
      if (ready_fds <= 0) continue;
      if (FD_ISSET(connector, &write_set)) {
        int socket_error = 0;
        SocketLength length = sizeof(socket_error);
        if (getsockopt(connector, SOL_SOCKET, SO_ERROR,
                       reinterpret_cast<char*>(&socket_error), &length) == 0 &&
            socket_error == 0) {
          connected = true;
          break;
        }
      }
      if (FD_ISSET(listener, &read_set)) {
        const SocketHandle accepted =
            accept(listener, nullptr, nullptr);
#ifdef TCP_PUNCH_TRACE
        std::fprintf(stderr, "punch attempt=%d accept fd=%lld\n", attempt,
                     static_cast<long long>(accepted));
#endif
        if (accepted != kInvalidSocket) {
          CloseSocket(accepted);
          connected = true;
          break;
        }
      }
    }
    if (connected) {
      result.connected = true;
      result.error = 0;
      LOG_INFO("TCP punch connected {}:{} -> {}:{} attempt={}", local.ip,
               local.port, resolved, remote.port, attempt);
      // The peer completes the handshake from its accept queue. Keep our end
      // open briefly so a probe on either side observes the connection before
      // this reachability helper tears it down.
      std::this_thread::sleep_for(std::chrono::milliseconds(200));
      CloseSocket(listener);
      CloseSocket(connector);
      return true;
    }
    CloseSocket(listener);
    CloseSocket(connector);
    result.error = LastSocketError();
    if (attempt < attempts)
      std::this_thread::sleep_for(std::chrono::milliseconds(50));
  }
  LOG_INFO("TCP punch failed {}:{} -> {}:{} attempts={} error={}", local.ip,
           local.port, resolved, remote.port, result.attempts, result.error);
  return false;
}

bool TcpStunProbe(const TcpPunchEndpoint& server, int timeout_ms,
                  TcpPunchEndpoint& mapped, std::string& error,
                  uint16_t local_port, TcpPunchEndpoint* local) {
  mapped = {};
  error.clear();
  if (local) *local = {};
  if (!EnsureSockets() || server.port == 0) {
    error = "invalid endpoint";
    return false;
  }
  sockaddr_in destination{};
  std::string resolved;
  if (!ResolveIpv4(server.ip, server.port, destination, resolved)) {
    error = "resolve failed";
    return false;
  }
  const SocketHandle socket = ::socket(AF_INET, SOCK_STREAM, 0);
  if (socket == kInvalidSocket) {
    error = "socket failed";
    return false;
  }
  if (local_port != 0) {
    const TcpPunchEndpoint bind_endpoint{"0.0.0.0", local_port};
    if (!BindLocal(socket, bind_endpoint)) {
      error = "bind failed";
      CloseSocket(socket);
      return false;
    }
  }
  if (!ConnectWithTimeout(socket, destination, timeout_ms)) {
    error = "connect failed";
    CloseSocket(socket);
    return false;
  }
  if (local) {
    sockaddr_in bound{};
    SocketLength length = sizeof(bound);
    if (getsockname(socket, reinterpret_cast<sockaddr*>(&bound), &length) == 0) {
      char text[INET_ADDRSTRLEN] = {};
      if (inet_ntop(AF_INET, &bound.sin_addr, text, sizeof(text))) {
        local->ip = text;
        local->port = ntohs(bound.sin_port);
      }
    }
  }
  uint8_t transaction[12];
  if (RAND_bytes(transaction, sizeof(transaction)) != 1) {
    error = "random failed";
    CloseSocket(socket);
    return false;
  }
  uint8_t frame[2 + 20] = {};
  frame[0] = 0;
  frame[1] = 0;
  frame[2] = 0x00;
  frame[3] = 0x01;
  frame[4] = 0x00;
  frame[5] = 0x00;
  frame[6] = 0x21;
  frame[7] = 0x12;
  frame[8] = 0xA4;
  frame[9] = 0x42;
  std::memcpy(frame + 10, transaction, sizeof(transaction));
  int sent = 0;
  while (sent < static_cast<int>(sizeof(frame))) {
    const int n = static_cast<int>(
        send(socket, reinterpret_cast<const char*>(frame) + sent,
             static_cast<int>(sizeof(frame)) - sent, 0));
    if (n <= 0) {
      error = "send failed";
      CloseSocket(socket);
      return false;
    }
    sent += n;
  }
  uint8_t prefix[2];
  if (!ReadExact(socket, prefix, sizeof(prefix), NowMs() + timeout_ms)) {
    error = "read length failed";
    CloseSocket(socket);
    return false;
  }
  const size_t body = (static_cast<size_t>(prefix[0]) << 8) | prefix[1];
  if (body > 1024) {
    error = "oversized response";
    CloseSocket(socket);
    return false;
  }
  std::vector<uint8_t> response(2 + 20 + body);
  std::memcpy(response.data(), prefix, sizeof(prefix));
  if (!ReadExact(socket, response.data() + 2, 20 + body, NowMs() + timeout_ms)) {
    error = "read message failed";
    CloseSocket(socket);
    return false;
  }
  CloseSocket(socket);
  if (!ParseTcpStunBinding(response.data(), response.size(), mapped)) {
    error = "invalid binding response";
    return false;
  }
  LOG_INFO("TCP STUN mapped endpoint: {}:{} via {}:{}", mapped.ip, mapped.port,
           resolved, server.port);
  return true;
}

}  // namespace minirtc
