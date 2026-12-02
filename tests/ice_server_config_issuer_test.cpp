#include "ice_server_config_issuer.h"

#include <iostream>
#include <string>

namespace {

bool HasTurnTls(const nlohmann::json& config) {
  for (const auto& server : config["ice"]["servers"]) {
    for (const auto& url : server["urls"]) {
      if (url.get<std::string>().rfind("turns:", 0) == 0) return true;
    }
  }
  return false;
}

bool HasTurnTlsCredentials(const nlohmann::json& config) {
  for (const auto& server : config["ice"]["servers"]) {
    if (server["urls"].empty()) continue;
    if (server["urls"][0].get<std::string>().rfind("turns:", 0) != 0)
      continue;
    return server.contains("username") && server.contains("credential") &&
           server.contains("expires_at");
  }
  return false;
}

}  // namespace

int main() {
  int failures = 0;
  auto expect = [&failures](bool condition, const std::string& message) {
    if (!condition) {
      std::cerr << "FAIL: " << message << std::endl;
      ++failures;
    }
  };

  {
    nlohmann::json servers = nlohmann::json::array(
        {{{"urls", {"stun:turn.example.com:3478"}}},
         {{"urls", {"turn:turn.example.com:3478?transport=udp",
                    "turn:turn.example.com:3478?transport=tcp"}}},
         {{"urls", {"turns:turn.example.com:5349?transport=tcp"}}}});
    IceServerConfigIssuer issuer(servers, "shared-secret", 3600);

    const auto legacy = issuer.Issue("device-1", false);
    expect(!HasTurnTls(legacy), "legacy client receives no turns: entry");
    expect(legacy.contains("turn") && legacy["turn"].value("port", 0) == 3478,
           "legacy client keeps the plain TURN shortcut");
    expect(legacy["ice"]["servers"].size() == 2,
           "legacy client receives STUN and plain TURN entries");

    const auto modern = issuer.Issue("device-1", true);
    expect(HasTurnTls(modern), "capable client receives the turns: entry");
    expect(HasTurnTlsCredentials(modern),
           "turns: entry carries TURN REST credentials");
    expect(modern["ice"]["servers"].size() == 3,
           "capable client receives every configured entry");
    bool canonical = false;
    for (const auto& server : modern["ice"]["servers"]) {
      for (const auto& url : server["urls"]) {
        if (url == "turns:turn.example.com:5349?transport=tcp")
          canonical = true;
      }
    }
    expect(canonical, "turns: URL is normalized with the TCP transport");
  }

  {
    nlohmann::json mixed = nlohmann::json::array(
        {{{"urls", {"turn:turn.example.com:3478",
                    "turns:turn.example.com:5349"}}}});
    bool rejected = false;
    try {
      IceServerConfigIssuer issuer(mixed, "shared-secret", 3600);
    } catch (const std::invalid_argument&) {
      rejected = true;
    }
    expect(rejected, "turn: and turns: URLs cannot share one entry");
  }

  {
    nlohmann::json udp_tls = nlohmann::json::array(
        {{{"urls", {"turns:turn.example.com:5349?transport=udp"}}}});
    bool rejected = false;
    try {
      IceServerConfigIssuer issuer(udp_tls, "shared-secret", 3600);
    } catch (const std::invalid_argument&) {
      rejected = true;
    }
    expect(rejected, "turns: rejects the UDP transport");
  }

  if (failures == 0) std::cout << "ICE issuer tests passed" << std::endl;
  return failures == 0 ? 0 : 1;
}
