/*
 * Copyright (c) 2026 by DI JUNKUN, All Rights Reserved.
 *
 * Same-socket UDP NAT behavior probing. The STUN attribute encoding follows
 * RFC 5389/5780; the mapping/filtering classification mirrors fastp2p's
 * NAT4 probing (MIT) and reports a compatible natLevel.
 */

#ifndef _NAT_BEHAVIOR_H_
#define _NAT_BEHAVIOR_H_

#include <atomic>
#include <cstdint>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace minirtc {

struct NatProbeEndpoint {
  std::string host;
  uint16_t port = 3478;
};

struct NatMappingObservation {
  std::string server_ip;
  uint16_t server_port = 0;
  std::string mapped_ip;
  uint16_t mapped_port = 0;
};

struct NatBehavior {
  // fastp2p-compatible UDP NAT level:
  // 0 not measured, 1 full cone, 2 address-restricted, 3 port-restricted,
  // 4 symmetric, 5 cone with unknown filtering, 6 no NAT,
  // 7 no NAT with inbound filtering.
  int level = 0;
  std::string mapping = "unknown";
  std::string filtering = "unknown";
  std::string mapped_ip;
  uint16_t mapped_port = 0;
  int samples = 0;
};

// Classify observations made from one socket. `filtering` is one of
// "endpoint-independent", "address-dependent", "address-port-dependent" or
// "unknown". Fewer than two distinct destinations leave the level unmeasured.
inline NatBehavior ClassifyNatBehavior(
    const std::vector<NatMappingObservation>& observations,
    const std::string& filtering, const std::string& local_ip = {},
    uint16_t local_port = 0) {
  NatBehavior result;
  result.filtering = filtering.empty() ? "unknown" : filtering;
  std::set<std::pair<std::string, uint16_t>> seen;
  std::vector<NatMappingObservation> samples;
  for (const auto& observation : observations) {
    if (observation.server_ip.empty() || !observation.server_port ||
        observation.mapped_ip.empty() || !observation.mapped_port)
      continue;
    if (!seen.emplace(observation.server_ip, observation.server_port).second)
      continue;
    samples.push_back(observation);
  }
  result.samples = static_cast<int>(samples.size());
  if (samples.empty()) return result;
  result.mapped_ip = samples.front().mapped_ip;
  result.mapped_port = samples.front().mapped_port;
  const bool no_nat = !local_ip.empty() && result.mapped_ip == local_ip &&
                      (!local_port || result.mapped_port == local_port);
  if (samples.size() < 2) {
    result.mapping = "single-sample";
    if (no_nat)
      result.level =
          result.filtering == "endpoint-independent" ? 6 : 7;
    return result;
  }
  bool stable = true;
  for (const auto& sample : samples) {
    stable &= sample.mapped_ip == result.mapped_ip &&
              sample.mapped_port == result.mapped_port;
  }
  if (stable) {
    result.mapping = "endpoint-independent";
  } else {
    // Two destinations on the same IP but different ports separate
    // address-dependent mapping from address-port-dependent (symmetric).
    bool same_ip_different_port = false;
    bool address_port_dependent = false;
    for (size_t i = 0; i < samples.size(); ++i) {
      for (size_t j = i + 1; j < samples.size(); ++j) {
        if (samples[i].server_ip != samples[j].server_ip ||
            samples[i].server_port == samples[j].server_port)
          continue;
        same_ip_different_port = true;
        if (samples[i].mapped_port != samples[j].mapped_port)
          address_port_dependent = true;
      }
    }
    if (address_port_dependent)
      result.mapping = "address-port-dependent";
    else if (same_ip_different_port)
      result.mapping = "address-dependent";
    else
      result.mapping = "address-dependent-or-symmetric";
  }
  const bool direct_mapping =
      !local_ip.empty() && result.mapped_ip == local_ip &&
      (!local_port || result.mapped_port == local_port);
  if (direct_mapping) {
    result.level = result.filtering == "endpoint-independent" ? 6 : 7;
    return result;
  }
  if (result.mapping == "endpoint-independent") {
    if (result.filtering == "endpoint-independent")
      result.level = 1;
    else if (result.filtering == "address-dependent")
      result.level = 2;
    else if (result.filtering == "address-port-dependent")
      result.level = 3;
    else
      result.level = 5;
  } else {
    // Address-dependent and symmetric mappings cannot be punched by simple
    // endpoint exchange; keep them on the wide/stepped strategy.
    result.level = 4;
  }
  return result;
}

class NatBehaviorProbe {
 public:
  explicit NatBehaviorProbe(std::vector<NatProbeEndpoint> endpoints);
  ~NatBehaviorProbe();
  NatBehaviorProbe(const NatBehaviorProbe&) = delete;
  NatBehaviorProbe& operator=(const NatBehaviorProbe&) = delete;

  void Start();
  void Stop();
  NatBehavior Result() const;
  bool finished() const { return finished_.load(std::memory_order_acquire); }

 private:
  void Run();
  void Store(NatBehavior result);

  std::vector<NatProbeEndpoint> endpoints_;
  mutable std::mutex mutex_;
  NatBehavior result_;
  std::thread thread_;
  std::atomic<bool> stop_{false};
  std::atomic<bool> started_{false};
  std::atomic<bool> finished_{false};
};

}  // namespace minirtc

#endif
