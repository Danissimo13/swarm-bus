#include "interface/standby.hpp"

#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <optional>

#include "infrastructure/system.hpp"
#include "interface/agent_guide.hpp"
#include "interface/hook_handler.hpp"

namespace swarm {
namespace {

constexpr Millis kSessionCheckInterval = 500;
constexpr Millis kRenewInterval = 10 * kSecond;
constexpr Millis kTimeToFallAsleep = 5 * kSecond;
constexpr int kSleepOn = 0;
constexpr int kWakeUp = 2;

int sessionProcess() {
  const char* announced = std::getenv("CLAUDE_PID");
  const int process = announced ? std::atoi(announced) : 0;
  return process > 0 ? process : parentProcessId();
}

bool answersOnlyOnce(const Strings& commandLine) {
  const auto has = [&](const std::string& argument) {
    return std::find(commandLine.begin(), commandLine.end(), argument) != commandLine.end();
  };
  return (has("-p") || has("--print")) && !has("stream-json") && !has("--input-format=stream-json");
}

class Watch {
 public:
  Watch(const BusClient& client, std::string key) : client_(client), key_(std::move(key)), events_(client) {}

  int keep(int session) {
    const SystemClock clock;
    const auto startedAt = clock.now();
    Millis renewedAt = 0;
    while (isTakingInput(session)) {
      const bool hasNews = events_.waitForChange(kSessionCheckInterval);
      if (!hasNews && clock.now() - renewedAt < kRenewInterval) continue;
      const auto standby = renew();
      if (!standby) continue;
      if (!isStillAsleep(*standby)) {
        const bool mayYetFallAsleep = !asleepSince_ && clock.now() - startedAt < kTimeToFallAsleep;
        if (mayYetFallAsleep) continue;
        return kSleepOn;
      }
      renewedAt = clock.now();
      asleepSince_ = standby->at("since").get<Millis>();
      if (const auto& messages = standby->at("messages"); !messages.empty()) return wakeWith(messages);
    }
    if (!isRunning(session)) leave();
    return kSleepOn;
  }

 private:
  std::optional<Json> renew() const {
    try {
      return client_.call("agent.standby", {{"key", key_}});
    } catch (const BusUnavailable&) {
      return std::nullopt;
    }
  }

  bool isStillAsleep(const Json& standby) const {
    return standby.at("asleep") && (!asleepSince_ || *asleepSince_ == standby.at("since"));
  }

  static int wakeWith(const Json& messages) {
    std::cerr << "You were asleep and swarm-bus woke you for these messages:\n" << describeMessages(messages);
    return kWakeUp;
  }

  void leave() const {
    const auto standby = renew();
    if (standby && asleepSince_ && isStillAsleep(*standby)) client_.call("agent.leave", {{"agent", standby->at("agent")}});
  }

  const BusClient& client_;
  std::string key_;
  BusEvents events_;
  std::optional<Millis> asleepSince_;
};

}

int standByWhileAsleep(const BusClient& client, const std::string& provider, const Json& input) {
  const int session = sessionProcess();
  if (answersOnlyOnce(commandLineOf(session))) return kSleepOn;
  return Watch(client, agentKey(provider, input)).keep(session);
}

}
