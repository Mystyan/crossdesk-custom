#include "punch_scheduler.h"

#include <openssl/rand.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <tuple>

#include "nat_traversal.h"

namespace minirtc {
using namespace punch;
PunchMapping ClassifyPunchMapping(const PunchMappingSnapshot& s, uint64_t gen,
                                  int64_t now, uint32_t age) {
  if (!s.socket || !gen || s.generation != gen || !s.local_port ||
      !ValidIpv4(s.local_ip) || s.component != 1 || s.foundation.empty() ||
      s.samples.empty() || s.samples.size() > 32)
    return PunchMapping::Unknown;
  // Distinct destinations, not just distinct IPs: two STUN ports on the same
  // host still reveal whether the mapping depends on the destination.
  std::set<std::pair<std::string, uint16_t>> servers;
  std::set<uint16_t> ports;
  std::string ip;
  for (const auto& sample : s.samples) {
    if (sample.socket != s.socket || sample.generation != gen ||
        sample.received_ms > now || now - sample.received_ms > age ||
        !IsPublicIpv4ForPrediction(sample.server_ip) || !sample.server_port ||
        !IsPublicIpv4ForPrediction(sample.mapped_ip) || !sample.mapped_port)
      return PunchMapping::Unknown;
    if (!ip.empty() && ip != sample.mapped_ip) return PunchMapping::Unknown;
    ip = sample.mapped_ip;
    servers.emplace(sample.server_ip, sample.server_port);
    ports.insert(sample.mapped_port);
  }
  if (servers.size() < 2) {
    // A single destination cannot prove endpoint independence. A preserved
    // port behaves like a stable mapping; anything else keeps the wide pool
    // role so a stable peer can still act as the anchor.
    if (ip.empty()) return PunchMapping::Unknown;
    return s.samples.front().mapped_port == s.local_port
               ? PunchMapping::StableObserved
               : PunchMapping::DependentObserved;
  }
  return ports.size() == 1 ? PunchMapping::StableObserved
                           : PunchMapping::DependentObserved;
}
std::optional<PunchMappingSnapshot> SelectPunchMapping(
    const std::vector<PunchMappingSnapshot>& snapshots,
    const std::string& selected_ip, uint16_t selected_port, uint64_t gen,
    int64_t now, uint32_t age) {
  using Rank = std::tuple<int, int, int64_t, std::string, uint16_t, std::string,
                          uint64_t>;
  std::optional<Rank> best;
  std::optional<PunchMappingSnapshot> chosen;
  for (auto snapshot : snapshots) {
    snapshot.samples.erase(
        std::remove_if(
            snapshot.samples.begin(), snapshot.samples.end(),
            [&](const auto& sample) { return now - sample.received_ms > age; }),
        snapshot.samples.end());
    const auto mapping = ClassifyPunchMapping(snapshot, gen, now, age);
    if (mapping == PunchMapping::Unknown) continue;
    const bool same_ip = snapshot.local_ip == selected_ip;
    const int path =
        same_ip ? (snapshot.local_port == selected_port ? 0 : 1) : 2;
    const auto oldest =
        std::min_element(snapshot.samples.begin(), snapshot.samples.end(),
                         [](const auto& a, const auto& b) {
                           return a.received_ms < b.received_ms;
                         });
    // Route affinity wins over mapping class. Within that preference, a stable
    // mapping can anchor a dependent peer; fresher samples leave more time to
    // finish. Identity only breaks otherwise equivalent ties, never picks the
    // interface before route affinity as map iteration used to do.
    const Rank rank{path,
                    mapping == PunchMapping::StableObserved ? 0 : 1,
                    -oldest->received_ms,
                    snapshot.local_ip,
                    snapshot.local_port,
                    snapshot.foundation,
                    snapshot.socket};
    if (!best || rank < *best) {
      best = rank;
      chosen = std::move(snapshot);
    }
  }
  return chosen;
}
PunchPortPattern AnalyzePunchPortPattern(const PunchMappingSnapshot& s,
                                         int64_t now_ms, uint32_t max_age_ms) {
  PunchPortPattern p;
  struct Sample {
    uint32_t sequence;
    uint16_t port;
    int64_t received_ms;
    std::string server_ip;
    uint16_t server_port;
  };
  std::vector<Sample> samples;
  std::set<std::pair<std::string, uint16_t>> destinations;
  if (!s.socket || !s.generation) return p;
  for (const auto& sample : s.samples) {
    if (sample.socket != s.socket || sample.generation != s.generation ||
        !sample.server_port || !sample.mapped_port ||
        !IsPublicIpv4ForPrediction(sample.server_ip) ||
        !IsPublicIpv4ForPrediction(sample.mapped_ip))
      continue;
    if (sample.received_ms > now_ms ||
        now_ms - sample.received_ms > int64_t(max_age_ms))
      continue;
    if (!destinations.emplace(sample.server_ip, sample.server_port).second)
      continue;
    samples.push_back({sample.sequence, sample.mapped_port,
                       sample.received_ms, sample.server_ip, sample.server_port});
  }
  if (samples.empty()) return p;
  std::sort(samples.begin(), samples.end(),
            [](const Sample& a, const Sample& b) {
              return a.sequence != b.sequence ? a.sequence < b.sequence
                                              : a.received_ms < b.received_ms;
            });
  p.samples = static_cast<int>(samples.size());
  p.base_port = samples.back().port;
  p.low_port = p.high_port = samples.front().port;
  p.newest_sample_ms = samples.front().received_ms;
  p.oldest_sample_ms = samples.front().received_ms;
  for (const auto& sample : samples) {
    p.low_port = std::min(p.low_port, sample.port);
    p.high_port = std::max(p.high_port, sample.port);
    p.newest_sample_ms = std::max(p.newest_sample_ms, sample.received_ms);
    p.oldest_sample_ms = std::min(p.oldest_sample_ms, sample.received_ms);
  }
  const auto clamp_band = [&](int margin) {
    p.band_low = static_cast<uint16_t>(
        std::max(1024, int(p.low_port) - margin));
    p.band_high = static_cast<uint16_t>(
        std::min(65535, int(p.high_port) + margin));
  };
  if (samples.size() < 2) {
    p.kind = "single";
    clamp_band(128);
    return p;
  }
  bool stable = true;
  for (const auto& sample : samples)
    stable &= sample.port == samples.front().port;
  if (stable) {
    p.kind = "stable";
    p.band_low = p.band_high = p.base_port;
    return p;
  }
  std::vector<int> deltas;
  bool same_direction = true;
  int direction = 0;
  for (size_t i = 1; i < samples.size(); ++i) {
    const int delta = int(samples[i].port) - int(samples[i - 1].port);
    deltas.push_back(delta);
    if (delta != 0) {
      const int sign = delta > 0 ? 1 : -1;
      if (!direction)
        direction = sign;
      else if (sign != direction)
        same_direction = false;
    }
  }
  if (same_direction && direction != 0) {
    bool equal = true;
    const int first = deltas.front();
    for (int delta : deltas)
      equal &= delta == first;
    if (equal && std::abs(first) <= 64) {
      p.kind = "linear";
      p.step = first;
      p.direction = direction;
    } else {
      std::vector<int> sorted = deltas;
      std::sort(sorted.begin(), sorted.end());
      const int median = sorted[sorted.size() / 2];
      if (std::abs(median) <= 256) {
        p.kind = "drift";
        p.step = median != 0 ? median : direction;
        p.direction = direction;
        int max_error = 0;
        for (int delta : deltas)
          max_error = std::max(max_error, std::abs(delta - p.step));
        p.error_margin = std::min(128, std::max(8, max_error * 2 + 4));
        const int64_t span_ms = p.newest_sample_ms - p.oldest_sample_ms;
        if (span_ms >= 50) {
          const double port_delta =
              double(int(samples.back().port) - int(samples.front().port));
          p.rate_per_sec = port_delta * 1000.0 / double(span_ms);
          if (p.rate_per_sec > 4096.0) p.rate_per_sec = 4096.0;
          if (p.rate_per_sec < -4096.0) p.rate_per_sec = -4096.0;
        }
      }
    }
  }
  if (p.kind == "unknown") p.kind = "irregular";
  // Compact observed spans indicate a port-block allocation (PBA) region.
  if (p.high_port > p.low_port && p.high_port - p.low_port <= 1024) {
    clamp_band(std::max(64, p.error_margin));
  } else {
    p.band_low = p.band_high = 0;
  }
  return p;
}

std::vector<uint16_t> PredictPunchPorts(const PunchPortPattern& pattern,
                                        int64_t now_ms, size_t max_ports,
                                        const std::set<uint16_t>& exclude) {
  std::vector<uint16_t> out;
  if (!max_ports || !pattern.base_port) return out;
  std::set<uint16_t> seen(exclude.begin(), exclude.end());
  const auto full = [&] { return out.size() >= max_ports; };
  const auto add = [&](int port) {
    if (port < 1024 || port > 65535 || full()) return;
    const auto value = static_cast<uint16_t>(port);
    if (seen.insert(value).second) out.push_back(value);
  };
  int64_t elapsed = now_ms > pattern.newest_sample_ms
                        ? now_ms - pattern.newest_sample_ms
                        : 0;
  elapsed = std::min<int64_t>(elapsed, 15000);
  int shift = 0;
  if (pattern.rate_per_sec != 0.0 && elapsed > 0) {
    double predicted = pattern.rate_per_sec * (double(elapsed) / 1000.0);
    predicted = std::max(-2048.0, std::min(2048.0, predicted));
    shift = static_cast<int>(std::llround(predicted));
  }
  const int base = int(pattern.base_port) + shift;
  int step = pattern.step != 0 ? pattern.step : pattern.direction;
  int direction = pattern.direction;
  if (pattern.kind == "linear" || pattern.kind == "drift") {
    if (step == 0) step = direction != 0 ? direction : 1;
    if (step > 0)
      direction = 1;
    else if (step < 0)
      direction = -1;
    add(base);
    // Continue the observed allocation staircase first.
    const size_t directional_limit =
        std::min(max_ports, size_t(pattern.kind == "linear" ? 256 : 160));
    for (size_t k = 1; !full() && out.size() < directional_limit; ++k)
      add(base + step * static_cast<int>(k));
    // Drift uncertainty band around the latest observation.
    const int margin =
        std::max(pattern.error_margin, pattern.kind == "drift" ? 32 : 16);
    for (int offset = 1; !full() && offset <= margin; ++offset) {
      add(base + offset);
      add(base - offset);
    }
  } else {
    // Stable, single-sample and irregular patterns still allocate near the
    // observed block; expand symmetrically around the base port.
    const int window = pattern.kind == "stable" ? 8 : 128;
    for (int offset = 1; !full() && offset <= window; ++offset) {
      const int first = direction < 0 ? base - offset : base + offset;
      const int second = direction < 0 ? base + offset : base - offset;
      add(first);
      add(second);
    }
  }
  if (pattern.band_low && pattern.band_high) {
    const int low = std::max(1024, int(pattern.band_low) + shift);
    const int high = std::min(65535, int(pattern.band_high) + shift);
    for (int port = low; !full() && port <= high; ++port) add(port);
  }
  return out;
}

PunchMappingSnapshot PunchSnapshotFromHello(const punch::Json& hello,
                                            int64_t now_ms) {
  PunchMappingSnapshot snapshot;
  if (!hello.is_object() || !hello.contains("base") ||
      !hello.contains("samples") || !hello["base"].is_object() ||
      !hello["samples"].is_array())
    return snapshot;
  const auto& base = hello["base"];
  if (!base.contains("socket") || !base.contains("ip") || !base.contains("port") ||
      !base.contains("foundation") || !base.contains("component"))
    return {};
  snapshot.socket = base["socket"].get<uint64_t>();
  snapshot.generation = 1;
  snapshot.local_ip = base["ip"];
  snapshot.local_port = base["port"];
  snapshot.foundation = base["foundation"];
  snapshot.component = base["component"];
  for (const auto& sample : hello["samples"]) {
    if (!sample.is_object() || !sample.contains("server") ||
        !sample.contains("server_port") || !sample.contains("ip") ||
        !sample.contains("port") || !sample.contains("age_ms") ||
        !sample.contains("sequence"))
      return {};
    const int64_t age = sample["age_ms"].get<int64_t>();
    snapshot.samples.push_back(
        {snapshot.socket, 1, sample["server"], sample["ip"],
         sample["server_port"], sample["port"], now_ms - age,
         sample["sequence"]});
  }
  return snapshot;
}

std::vector<uint16_t> BuildPunchProbePorts(
    const PunchPortPattern& pattern, int64_t now_ms, size_t count,
    size_t prediction_limit, const std::set<uint16_t>& exclude,
    const PunchRandom& random, bool reverse) {
  if (!count) return {};
  auto predicted = PredictPunchPorts(
      pattern, now_ms, std::min(count, prediction_limit), exclude);
  if (reverse) std::reverse(predicted.begin(), predicted.end());
  std::set<uint16_t> used = exclude;
  used.insert(predicted.begin(), predicted.end());
  auto sampled = SamplePunchPorts(count - predicted.size(), used, random);
  predicted.insert(predicted.end(), sampled.begin(), sampled.end());
  return predicted;
}

PunchConfig AdaptivePunchConfig(const PunchConfig& base, PunchMapping mapping) {
  PunchConfig adaptive = base;
  if (mapping == PunchMapping::StableObserved) {
    adaptive.target_port_count = std::min(base.target_port_count, 64u);
    adaptive.pool_probe_rounds = 1;
    adaptive.round_duration_ms = std::min(base.round_duration_ms, 6000u);
    adaptive.probe_pps = std::min(base.probe_pps, 96u);
    adaptive.burst_packets = std::min(base.burst_packets, 4u);
  } else if (mapping == PunchMapping::DependentObserved) {
    adaptive.target_port_count = std::max(base.target_port_count, 512u);
    adaptive.pool_probe_rounds = std::max(base.pool_probe_rounds, 2u);
    adaptive.round_duration_ms = std::max(base.round_duration_ms, 10000u);
    adaptive.probe_pps = std::max(base.probe_pps, 128u);
  } else {
    return base;
  }
  return adaptive.Validate() ? adaptive : base;
}
Json PunchBudgetJson(const PunchConfig& c) {
  return {{"pool_size", c.sockets()},
          {"target_port_count", c.target_port_count},
          {"probe_pps", c.probe_pps},
          {"burst_packets", c.burst_packets},
          {"pool_probe_rounds", c.pool_probe_rounds},
          {"round_duration_ms", c.round_duration_ms},
          {"ice_finish_reserve_ms", c.ice_finish_reserve_ms},
          {"probe_packet_budget", c.probe_packet_budget},
          {"control_packet_budget", c.control_packet_budget},
          {"promoted_endpoint_limit", c.promoted_endpoint_limit}};
}
std::optional<Json> PunchHello(const PunchMappingSnapshot& s,
                               const PunchConfig& c, uint64_t gen, int64_t now,
                               int64_t remaining, bool retry) {
  if (!c.enabled() || !c.Validate() || remaining <= 0 || remaining > 30000)
    return {};
  const PunchMapping mapping =
      ClassifyPunchMapping(s, gen, now, c.mapping_sample_max_age_ms);
  if (mapping == PunchMapping::Unknown) return {};
  const PunchConfig budget = AdaptivePunchConfig(c, mapping);
  Json samples = Json::array();
  // At most three distinct destinations keep HELLO below the datagram cap.
  // Preserve contradictory ports in preference to duplicate stable samples.
  auto ordered = s.samples;
  std::stable_sort(
      ordered.begin(), ordered.end(),
      [](const auto& a, const auto& b) { return a.sequence < b.sequence; });
  std::vector<PunchMappingSample> selected{ordered.front()};
  for (const auto& v : ordered)
    if (v.mapped_port != selected.front().mapped_port) {
      selected.push_back(v);
      break;
    }
  for (const auto& v : ordered) {
    if (selected.size() >= 3) break;
    if (std::none_of(selected.begin(), selected.end(),
                     [&](const auto& x) { return x.server_ip == v.server_ip; }))
      selected.push_back(v);
  }
  for (const auto& v : selected)
    samples.push_back({{"server", v.server_ip},
                       {"server_port", v.server_port},
                       {"ip", v.mapped_ip},
                       {"port", v.mapped_port},
                       {"age_ms", now - v.received_ms},
                       {"sequence", v.sequence}});
  Json hello = {{"base",
                 {{"ip", s.local_ip},
                  {"port", s.local_port},
                  {"socket", s.socket},
                  {"foundation", s.foundation},
                  {"component", s.component}}},
                {"samples", samples},
                {"budget", PunchBudgetJson(budget)},
                {"remaining_ms", remaining},
                {"mode", retry ? "pool-wide-retry" : "pool-wide"}};
  if (ControlPayload(Kind::Hello, hello).empty()) return {};
  return hello;
}
namespace {
PunchMapping ClassifyHello(const Json& h) {
  const auto snapshot = PunchSnapshotFromHello(h, 15000);
  return ClassifyPunchMapping(snapshot, 1, 15000);
}
}  // namespace
std::optional<Json> MakePunchPlan(const Json& offer, const Json& answer,
                                  bool allow_stable_pair) {
  if (ControlPayload(Kind::Hello, offer).empty() ||
      ControlPayload(Kind::Hello, answer).empty() ||
      offer["mode"] != answer["mode"])
    return {};
  const auto a = ClassifyHello(offer), b = ClassifyHello(answer);
  const bool stable_pair =
      allow_stable_pair && offer["mode"] == "pool-wide-retry" &&
      a == PunchMapping::StableObserved && b == PunchMapping::StableObserved;
  bool anchor_offer;
  if (stable_pair ||
      (a == PunchMapping::StableObserved &&
       b == PunchMapping::DependentObserved))
    anchor_offer = true;
  else if (b == PunchMapping::StableObserved &&
           a == PunchMapping::DependentObserved)
    anchor_offer = false;
  else if (a == PunchMapping::DependentObserved &&
           b == PunchMapping::DependentObserved)
    // Both peers allocate destination-dependent ports. Both sides open a
    // socket pool and sweep the peer's predicted allocation band (birthday
    // grid), mirroring fastp2p's symmetric-NAT punch fallback.
    anchor_offer = true;
  else
    return {};
  auto budget = offer["budget"];
  for (auto it = budget.begin(); it != budget.end(); ++it) {
    const auto x = it.value().get<uint32_t>(),
               y = answer["budget"][it.key()].get<uint32_t>();
    it.value() =
        it.key() == "ice_finish_reserve_ms" ? std::max(x, y) : std::min(x, y);
  }
  const auto remaining = std::min(offer["remaining_ms"].get<uint32_t>(),
                                  answer["remaining_ms"].get<uint32_t>());
  const auto reserve = budget["ice_finish_reserve_ms"].get<uint32_t>();
  // Leave room for bounded control retries/allocation; local clocks still own
  // the actual finish deadline, so this is not permission to extend a window.
  if (remaining <= reserve + 3000) return {};
  const auto duration = std::min(budget["round_duration_ms"].get<uint32_t>(),
                                 remaining - reserve - 3000);
  const auto& anchor = anchor_offer ? offer : answer;
  const auto& pool = anchor_offer ? answer : offer;
  Json plan = {{"anchor", anchor_offer ? "offer" : "answer"},
               {"anchor_endpoint",
                {{"ip", anchor["samples"][0]["ip"]},
                 {"port", anchor["samples"][0]["port"]}}},
               {"peer_ip", pool["samples"][0]["ip"]},
               {"budget", budget},
               {"duration_ms", duration},
               {"offer_hello", Digest(ControlPayload(Kind::Hello, offer))},
               {"answer_hello", Digest(ControlPayload(Kind::Hello, answer))}};
  if (stable_pair) plan["max_attempts"] = 1;
  return ControlPayload(Kind::Prepare, plan).empty()
             ? std::nullopt
             : std::optional<Json>(plan);
}
bool SecurePunchRandom(uint32_t& value) {
  return RAND_bytes(reinterpret_cast<unsigned char*>(&value), sizeof(value)) ==
         1;
}
std::vector<uint16_t> SamplePunchPorts(size_t count,
                                       const std::set<uint16_t>& exclude,
                                       const PunchRandom& random) {
  if (!count || count > 1024 || !random) return {};
  std::vector<uint16_t> ports;
  for (uint32_t p = 1024; p <= 65535; ++p)
    if (!exclude.count(static_cast<uint16_t>(p)))
      ports.push_back(static_cast<uint16_t>(p));
  if (count > ports.size()) return {};
  for (size_t i = 0; i < count; ++i) {
    const uint64_t bound = ports.size() - i, range = uint64_t{1} << 32;
    const uint64_t limit = range - range % bound;
    uint32_t value = 0;
    bool accepted = false;
    for (unsigned attempt = 0; attempt < 32; ++attempt) {
      if (!random(value)) return {};
      if (value < limit) {
        accepted = true;
        break;
      }
    }
    if (!accepted) return {};
    std::swap(ports[i], ports[i + value % bound]);
  }
  ports.resize(count);
  // Sort only the sampled subset: preserve random coverage of the full range
  // while probing its discrete ports in ascending order.
  std::sort(ports.begin(), ports.end());
  return ports;
}
PunchDeadlines MakePunchDeadlines(int64_t now, int64_t original,
                                  uint32_t duration, uint32_t reserve) {
  if (now < 0 || original <= now || original - now <= reserve || !duration ||
      duration > 15000 || reserve < 3000 || reserve > 15000)
    return {};
  const auto probe =
      now + std::min<int64_t>(duration, original - now - reserve);
  return {probe, std::min<int64_t>(original, probe + reserve)};
}
PunchTokenBucket::PunchTokenBucket(uint32_t rate, uint32_t burst, int64_t now)
    : rate_(rate), burst_(burst), tokens_(int64_t(burst) * 1000), last_(now) {}
bool PunchTokenBucket::Available(int64_t now) {
  if (now < last_) return false;
  const auto elapsed = std::min<int64_t>(now - last_, 1000 * int64_t(burst_));
  tokens_ =
      std::min<int64_t>(int64_t(burst_) * 1000, tokens_ + elapsed * rate_);
  last_ = now;
  return tokens_ >= 1000;
}
bool PunchTokenBucket::Take(int64_t now) {
  if (!Available(now)) return false;
  tokens_ -= 1000;
  return true;
}
std::optional<size_t> PunchRoundRobin::Peek(int64_t now) {
  if (done() || now < round_start_) return {};
  return index_;
}
void PunchRoundRobin::Commit(int64_t now) {
  if (!Peek(now)) return;
  if (index_ == 0) round_start_ = now;
  if (++index_ == count_) {
    index_ = 0;
    ++round_;
    round_start_ = std::max(round_start_ + 1000, now);
  }
}
}  // namespace minirtc
