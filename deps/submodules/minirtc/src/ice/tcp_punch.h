/*
 * Copyright (c) 2026 by DI JUNKUN, All Rights Reserved.
 *
 * TCP simultaneous-open primitive and STUN-over-TCP mapping probe. These are
 * the building blocks for a TCP punch fallback; the algorithm follows the
 * fastp2p approach (bind the advertised local port, dial the peer's observed
 * endpoint from both sides, retry while the NAT mappings are fresh).
 */

#ifndef _TCP_PUNCH_H_
#define _TCP_PUNCH_H_

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

namespace minirtc {

struct TcpPunchEndpoint {
  std::string ip;
  uint16_t port = 0;
};

struct TcpPunchResult {
  bool connected = false;
  int error = 0;
  int attempts = 0;
  std::string local_ip;
  uint16_t local_port = 0;
  std::string remote_ip;
  uint16_t remote_port = 0;
};

// Parse one STUN Binding success from a TCP frame. `frame` starts with the
// RFC 5389 2-byte body length and is followed by the 20-byte message plus body.
inline bool ParseTcpStunBinding(const uint8_t* frame, size_t size,
                                TcpPunchEndpoint& mapped) {
  if (!frame || size < 22) return false;
  const size_t body = (static_cast<size_t>(frame[0]) << 8) | frame[1];
  if (size != 2 + 20 + body) return false;
  const uint8_t* message = frame + 2;
  const uint16_t type = static_cast<uint16_t>(
      (static_cast<uint16_t>(message[0]) << 8) | message[1]);
  const uint32_t cookie = (static_cast<uint32_t>(message[4]) << 24) |
                          (static_cast<uint32_t>(message[5]) << 16) |
                          (static_cast<uint32_t>(message[6]) << 8) |
                          message[7];
  if (type != 0x0101 || cookie != 0x2112A442u) return false;
  size_t offset = 20;
  while (offset + 4 <= 20 + body) {
    const uint16_t attribute = static_cast<uint16_t>(
        (static_cast<uint16_t>(message[offset]) << 8) | message[offset + 1]);
    const size_t length = (static_cast<size_t>(message[offset + 2]) << 8) |
                          message[offset + 3];
    if (offset + 4 + length > 20 + body) return false;
    const uint8_t* value = message + offset + 4;
    if (attribute == 0x0020 && length >= 8 && value[0] == 0 && value[1] == 1) {
      const uint16_t port = static_cast<uint16_t>(
          (((static_cast<uint16_t>(value[2]) << 8) | value[3]) ^
           static_cast<uint16_t>(0x2112A442u >> 16)));
      if (!port) return false;
      const uint8_t cookie_bytes[4] = {0x21, 0x12, 0xA4, 0x42};
      uint8_t address[4];
      for (size_t i = 0; i < 4; ++i)
        address[i] = static_cast<uint8_t>(value[4 + i] ^ cookie_bytes[i]);
      if ((address[0] | address[1] | address[2] | address[3]) == 0 ||
          address[0] >= 224)
        return false;
      char text[32];
      std::snprintf(text, sizeof(text), "%u.%u.%u.%u", address[0], address[1],
                    address[2], address[3]);
      mapped.ip = text;
      mapped.port = port;
      return true;
    }
    offset += 4 + ((length + 3) & ~static_cast<size_t>(3));
  }
  return false;
}

// Both peers must bind the advertised local port and call this at the same
// time. Returns true when the TCP handshake completes; the socket is closed
// before returning (this is a reachability probe, not a stream).
bool TcpPunchAttempt(const TcpPunchEndpoint& local,
                     const TcpPunchEndpoint& remote, int timeout_ms,
                     TcpPunchResult& result);

// STUN Binding over TCP (RFC 5389 7.2.2) to learn the mapped TCP endpoint.
// When `local_port` is non-zero the probe binds that port first, so the punch
// can reuse the same NAT mapping. `local` receives the bound local endpoint.
bool TcpStunProbe(const TcpPunchEndpoint& server, int timeout_ms,
                  TcpPunchEndpoint& mapped, std::string& error,
                  uint16_t local_port = 0,
                  TcpPunchEndpoint* local = nullptr);

}  // namespace minirtc

#endif
