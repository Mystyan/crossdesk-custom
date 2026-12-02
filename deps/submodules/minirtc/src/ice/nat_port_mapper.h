/*
 * Copyright (c) 2026 by DI JUNKUN, All Rights Reserved.
 */

#ifndef _NAT_PORT_MAPPER_H_
#define _NAT_PORT_MAPPER_H_

#include <cstdint>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

namespace minirtc {

struct MappedPortEndpoint {
  std::string ip;
  uint16_t port = 0;
};

// Best-effort NAT-PMP (RFC 6886) / PCP (RFC 6887) port mapping for the ICE
// host candidate port. Desktop-only; mobile builds use the platform's own
// connectivity services instead. The mapper owns a worker thread, invokes the
// completion callback once, then renews the mapping until Stop().
class NatPortMapper {
 public:
  static bool PlatformSupported();

  NatPortMapper(std::string local_ip, uint16_t local_port);
  ~NatPortMapper();
  NatPortMapper(const NatPortMapper&) = delete;
  NatPortMapper& operator=(const NatPortMapper&) = delete;

  // The callback runs on the mapper thread. It receives nullopt when neither
  // protocol produced a usable external endpoint.
  void Start(std::function<void(std::optional<MappedPortEndpoint>)> done);
  void Stop();

 private:
  void Run();
  void Notify(std::optional<MappedPortEndpoint> endpoint);

  std::string local_ip_;
  uint16_t local_port_ = 0;
  std::function<void(std::optional<MappedPortEndpoint>)> done_;
  std::thread thread_;
  std::mutex mutex_;
  std::condition_variable cv_;
  bool stop_ = false;
  bool notified_ = false;
};

}  // namespace minirtc

#endif
