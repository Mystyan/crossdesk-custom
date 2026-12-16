#include <atomic>
#include <chrono>
#include <iostream>
#include <queue>
#include <string>
#include <thread>
#include <vector>

#include "ice_utils.h"
#include "nat_behavior.h"
#include "punch_config.h"
#include "tcp_punch.h"
#include "punch_coordinator.h"
#include "punch_protocol.h"
#include "punch_scheduler.h"

// Keep test assertions active after the library headers use the build's NDEBUG.
#undef NDEBUG
#include <cassert>

namespace {

using namespace minirtc;
using namespace minirtc::punch;

PunchConfig MakeConfig() {
  PunchConfig c;
  c.mode = PunchMode::PoolWide;
  return c;
}

PunchMappingSnapshot MakeSnapshot(uint64_t socket, const std::string& local_ip,
                                  uint16_t local_port,
                                  const std::string& foundation,
                                  const std::string& mapped_ip,
                                  const std::vector<std::pair<std::string, uint16_t>>& server_ports,
                                  int64_t now_ms) {
  PunchMappingSnapshot s;
  s.socket = socket;
  s.generation = 1;
  s.local_ip = local_ip;
  s.local_port = local_port;
  s.foundation = foundation;
  s.component = 1;
  uint32_t seq = 1;
  for (const auto& [server_ip, mapped_port] : server_ports) {
    s.samples.push_back(
        {socket, 1, server_ip, mapped_ip, 3478, mapped_port, now_ms - 200, seq++});
  }
  return s;
}

void TestSdpCapabilities() {
  const std::string full =
      "v=0\r\n"
      "a=x-minirtc-udp-punch:1\r\n"
      "a=x-minirtc-udp-punch-retry:1\r\n"
      "a=x-minirtc-udp-punch-stable-pair:1\r\n";
  assert(SupportsUdpPunch(full));
  assert(SupportsUdpPunchRetry(full));
  assert(SupportsUdpPunchStablePair(full));

  // Missing retry disables fallback.
  const std::string no_retry =
      "v=0\r\n"
      "a=x-minirtc-udp-punch:1\r\n"
      "a=x-minirtc-udp-punch-stable-pair:1\r\n";
  assert(!SupportsUdpPunchStablePair(no_retry));

  // Duplicate or unknown version disables fallback.
  const std::string dup =
      full + "a=x-minirtc-udp-punch-stable-pair:1\r\n";
  assert(!SupportsUdpPunchStablePair(dup));
  const std::string bad_ver =
      "a=x-minirtc-udp-punch:1\r\n"
      "a=x-minirtc-udp-punch-retry:1\r\n"
      "a=x-minirtc-udp-punch-stable-pair:2\r\n";
  assert(!SupportsUdpPunchStablePair(bad_ver));

  const std::string preserved = PreserveUdpPunchCapability(full, "v=0\n");
  assert(SupportsUdpPunch(preserved));
  assert(SupportsUdpPunchRetry(preserved));
  assert(SupportsUdpPunchStablePair(preserved));
}

void TestClassificationAndSelection() {
  const int64_t now = 10000;
  auto single = MakeSnapshot(1, "10.0.0.20", 52697, "f1", "203.0.113.20",
                             {{"192.0.2.1", 52697}}, now);
  auto stable = MakeSnapshot(2, "192.168.1.10", 58670, "f2", "198.51.100.10",
                             {{"192.0.2.1", 58670}, {"192.0.2.2", 58670}}, now);
  auto dependent = MakeSnapshot(3, "10.0.0.20", 64245, "f3", "203.0.113.20",
                                {{"192.0.2.1", 64245}, {"192.0.2.2", 11740}}, now);

  assert(ClassifyPunchMapping(single, 1, now) == PunchMapping::Unknown);
  assert(ClassifyPunchMapping(stable, 1, now) == PunchMapping::StableObserved);
  assert(ClassifyPunchMapping(dependent, 1, now) == PunchMapping::DependentObserved);
  assert(!SelectPunchMapping({single}, "10.0.0.20", 52697, 1, now));
}

void TestPlanMatrix() {
  const int64_t now = 10000;
  const auto cfg = MakeConfig();
  auto offer_stable = MakeSnapshot(1, "192.168.1.10", 58670, "f1", "198.51.100.10",
                                   {{"192.0.2.1", 58670}, {"192.0.2.2", 58670}}, now);
  auto answer_stable = MakeSnapshot(2, "10.0.0.20", 52697, "f2", "203.0.113.20",
                                    {{"192.0.2.1", 52697}, {"192.0.2.2", 52697}}, now);
  auto offer_dep = MakeSnapshot(5, "192.168.1.10", 64245, "f5", "198.51.100.10",
                                {{"192.0.2.1", 64245}, {"192.0.2.2", 11740}}, now);
  auto answer_dep = MakeSnapshot(3, "10.0.0.20", 64245, "f3", "203.0.113.20",
                                 {{"192.0.2.1", 64245}, {"192.0.2.2", 11740}}, now);
  auto answer_single = MakeSnapshot(4, "10.0.0.20", 52697, "f4", "203.0.113.20",
                                    {{"192.0.2.1", 52697}}, now);

  const auto stable_a = PunchHello(offer_stable, cfg, 1, now, 25000, true);
  const auto stable_b = PunchHello(answer_stable, cfg, 1, now, 25000, true);
  const auto dep_a = PunchHello(offer_dep, cfg, 1, now, 25000, true);
  const auto dep_b = PunchHello(answer_dep, cfg, 1, now, 25000, true);
  assert(stable_a && stable_b && dep_a && dep_b);
  assert((*stable_a)["mode"] == "pool-wide-retry");
  assert(!MakePunchPlan(*stable_a, *stable_b));

  const auto plan_ss = MakePunchPlan(*stable_a, *stable_b, true);
  assert(plan_ss && (*plan_ss)["max_attempts"] == 1);
  assert((*plan_ss)["anchor"] == "offer");
  assert((*plan_ss)["anchor_endpoint"]["ip"] == "198.51.100.10");
  assert((*plan_ss)["anchor_endpoint"]["port"] == 58670);
  assert((*plan_ss)["peer_ip"] == "203.0.113.20");

  const auto plan_sd = MakePunchPlan(*stable_a, *dep_b, true);
  const auto plan_ds = MakePunchPlan(*dep_a, *stable_b, true);
  assert(plan_sd && (*plan_sd)["anchor"] == "offer");
  assert(plan_ds && (*plan_ds)["anchor"] == "answer");
  assert(plan_sd == MakePunchPlan(*stable_a, *dep_b));
  assert(plan_ds == MakePunchPlan(*dep_a, *stable_b));
  assert(!MakePunchPlan(*dep_a, *dep_b, true));
  assert(!PunchHello(answer_single, cfg, 1, now, 25000, true));
}

void TestNegotiationHandshakeStableStable() {
  const int64_t now = 10000;
  const int64_t deadline = now + 25000;
  const auto cfg = MakeConfig();
  auto offer_snap = MakeSnapshot(1, "192.168.1.10", 58670, "f1", "198.51.100.10",
                                 {{"192.0.2.1", 58670}, {"192.0.2.2", 58670}}, now);
  auto answer_snap = MakeSnapshot(2, "10.0.0.20", 52697, "f2", "203.0.113.20",
                                  {{"192.0.2.1", 52697}, {"192.0.2.2", 52697}}, now);

  auto offer_hello = PunchHello(offer_snap, cfg, 1, now, 25000, true);
  auto answer_hello = PunchHello(answer_snap, cfg, 1, now, 25000, true);
  assert(offer_hello && answer_hello);

  Keys keys{};
  for (size_t i = 0; i < 32; ++i) {
    keys.offer_control[i] = static_cast<uint8_t>(i + 1);
    keys.answer_control[i] = static_cast<uint8_t>(i + 33);
    keys.offer_probe[i] = static_cast<uint8_t>(i + 65);
    keys.answer_probe[i] = static_cast<uint8_t>(i + 97);
  }
  const Id gen = GenerationId(GenerationContext("ufragA", "ufragB"));

  std::queue<Bytes> to_answer, to_offer;
  bool offer_started = false, answer_started = false;
  std::string offer_anchor, answer_anchor;

  PunchNegotiation::Hooks offer_hooks;
  offer_hooks.send = [&](const Bytes& b) { to_answer.push(b); };
  offer_hooks.plan = [](const Json& l, const Json& r) { return MakePunchPlan(l, r, true); };
  offer_hooks.prepare = [&](const Json& p) {
    offer_anchor = p["anchor"].get<std::string>();
    return true;
  };
  offer_hooks.start = [&](const Id&, const Json&, int64_t) { offer_started = true; };
  offer_hooks.random_round = [](Id& r) {
    r.fill(0x42);
    return true;
  };

  PunchNegotiation::Hooks answer_hooks;
  answer_hooks.send = [&](const Bytes& b) { to_offer.push(b); };
  answer_hooks.plan = [](const Json& l, const Json& r) { return MakePunchPlan(r, l, true); };
  answer_hooks.prepare = [&](const Json& p) {
    answer_anchor = p["anchor"].get<std::string>();
    return true;
  };
  answer_hooks.start = [&](const Id&, const Json&, int64_t) { answer_started = true; };
  answer_hooks.random_round = [](Id& r) {
    r.fill(0x24);
    return true;
  };

  PunchNegotiation offer_neg(true, gen, keys, std::move(offer_hooks));
  PunchNegotiation answer_neg(false, gen, keys, std::move(answer_hooks));
  assert(offer_neg.Begin(*offer_hello, now, deadline));
  assert(answer_neg.Begin(*answer_hello, now, deadline));

  for (int step = 0; step < 16 && (!to_answer.empty() || !to_offer.empty()); ++step) {
    while (!to_answer.empty()) {
      auto pkt = std::move(to_answer.front());
      to_answer.pop();
      answer_neg.Receive(pkt.data(), pkt.size(), now + step * 10);
    }
    while (!to_offer.empty()) {
      auto pkt = std::move(to_offer.front());
      to_offer.pop();
      offer_neg.Receive(pkt.data(), pkt.size(), now + step * 10);
    }
  }

  assert(offer_started && answer_started);
  assert(offer_anchor == "offer" && answer_anchor == "offer");
}

void TestNatBehaviorClassification() {
  using minirtc::ClassifyNatBehavior;
  using minirtc::NatMappingObservation;

  const auto full_cone = ClassifyNatBehavior(
      {{"192.0.2.1", 3478, "198.51.100.1", 50000},
       {"192.0.2.2", 3478, "198.51.100.1", 50000}},
      "endpoint-independent");
  assert(full_cone.mapping == "endpoint-independent");
  assert(full_cone.level == 1);

  const auto symmetric = ClassifyNatBehavior(
      {{"192.0.2.1", 3478, "198.51.100.1", 50000},
       {"192.0.2.1", 3479, "198.51.100.1", 50001}},
      "unknown");
  assert(symmetric.mapping == "address-port-dependent");
  assert(symmetric.level == 4);

  const auto single = ClassifyNatBehavior(
      {{"192.0.2.1", 3478, "198.51.100.1", 50000}}, "unknown");
  assert(single.level == 0);
  assert(single.mapping == "single-sample");

  const auto direct = ClassifyNatBehavior(
      {{"192.0.2.1", 3478, "10.0.0.2", 40000},
       {"192.0.2.2", 3478, "10.0.0.2", 40000}},
      "endpoint-independent", "10.0.0.2", 40000);
  assert(direct.level == 6);

  const auto restricted = ClassifyNatBehavior(
      {{"192.0.2.1", 3478, "198.51.100.1", 50000},
       {"192.0.2.2", 3478, "198.51.100.1", 50000}},
      "address-port-dependent");
  assert(restricted.level == 3);
}

void TestTcpStunParsing() {
  uint8_t frame[2 + 20 + 12] = {};
  frame[0] = 0;
  frame[1] = 12;
  uint8_t* message = frame + 2;
  message[0] = 0x01;
  message[1] = 0x01;
  message[2] = 0x00;
  message[3] = 12;
  message[4] = 0x21;
  message[5] = 0x12;
  message[6] = 0xA4;
  message[7] = 0x42;
  // Transaction ID bytes 8..19 stay zero for this synthetic response.
  uint8_t* attribute = message + 20;
  attribute[0] = 0x00;
  attribute[1] = 0x20;
  attribute[2] = 0x00;
  attribute[3] = 0x08;
  attribute[4] = 0x00;
  attribute[5] = 0x01;
  const uint16_t xor_port = 54321 ^ 0x2112;
  attribute[6] = static_cast<uint8_t>(xor_port >> 8);
  attribute[7] = static_cast<uint8_t>(xor_port);
  const uint8_t address[4] = {203, 0, 113, 5};
  const uint8_t cookie[4] = {0x21, 0x12, 0xA4, 0x42};
  for (size_t i = 0; i < 4; ++i)
    attribute[8 + i] = static_cast<uint8_t>(address[i] ^ cookie[i]);

  minirtc::TcpPunchEndpoint mapped;
  assert(minirtc::ParseTcpStunBinding(frame, sizeof(frame), mapped));
  assert(mapped.ip == "203.0.113.5");
  assert(mapped.port == 54321);

  frame[1] = 8;  // Truncated body must fail.
  assert(!minirtc::ParseTcpStunBinding(frame, sizeof(frame), mapped));
}

void TestTcpPunchLoopback() {
  using minirtc::TcpPunchAttempt;
  using minirtc::TcpPunchEndpoint;
  using minirtc::TcpPunchResult;
  const uint16_t base = static_cast<uint16_t>(
      50000 + std::chrono::steady_clock::now().time_since_epoch().count() %
                  10000);
  const TcpPunchEndpoint a{"127.0.0.1", base};
  const TcpPunchEndpoint b{"127.0.0.1", static_cast<uint16_t>(base + 1)};
  std::atomic<int> ready{0};
  TcpPunchResult first, second;
  std::thread left([&] {
    ++ready;
    while (ready.load() < 2) std::this_thread::yield();
    TcpPunchAttempt(a, b, 1500, first);
  });
  std::thread right([&] {
    ++ready;
    while (ready.load() < 2) std::this_thread::yield();
    TcpPunchAttempt(b, a, 1500, second);
  });
  left.join();
  right.join();
  assert(first.connected && second.connected);
}

}  // namespace

int main() {
  TestSdpCapabilities();
  TestClassificationAndSelection();
  TestPlanMatrix();
  TestNegotiationHandshakeStableStable();
  TestNatBehaviorClassification();
  TestTcpStunParsing();
  TestTcpPunchLoopback();
  std::cout << "udp_punch_fallback_test: ALL PASSED\n";
  return 0;
}
