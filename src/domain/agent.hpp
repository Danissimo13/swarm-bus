#pragma once

#include "domain/message.hpp"

namespace swarm {

struct AgentProfile {
  std::string name;
  std::string provider;
  std::string task;
  std::string worktree;
  std::string branch;

  bool operator==(const AgentProfile&) const = default;
};

enum class Presence { Working, Waiting, Asleep };

struct AgentState {
  std::string id;
  std::string project;
  std::string key;
  AgentProfile profile;
  bool online = true;
  Millis joinedAt = 0;
  Millis lastSeenAt = 0;
  Sequence readUpTo = 0;
  Presence presence = Presence::Working;
  Millis presenceSince = 0;
  std::string waitingFor;
  Millis listeningUntil = 0;
  int wakesInRow = 0;
};

enum class Reach { Now, AfterStep, Waking, WhenAwake, WhenContinued, Never };

class Agent {
 public:
  static constexpr Millis kIdleLimit = 30 * kMinute;
  static constexpr Millis kListenLease = 30 * kSecond;
  static constexpr Millis kWaitLease = 5 * kSecond;
  static constexpr int kMaxWakesInRow = 15;

  explicit Agent(AgentState state) : state_(std::move(state)) {}

  const AgentState& state() const { return state_; }
  const std::string& id() const { return state_.id; }

  void describe(const AgentProfile& profile);
  void seen(Millis now);
  void keepAlive(Millis now) { state_.lastSeenAt = now; }
  void waitFor(const std::string& agentId, Millis now);
  void fallAsleep(Millis now);
  void listen(Millis now) { state_.listeningUntil = now + kListenLease; }
  void wake(Millis now);
  void hearFromUser() { state_.wakesInRow = 0; }
  void leave() { state_.online = false; }
  void readUpTo(Sequence sequence);
  bool isIdle(Millis now) const { return state_.online && now - state_.lastSeenAt > kIdleLimit; }
  bool isWaiting(Millis now) const {
    return state_.online && state_.presence == Presence::Waiting && now - state_.lastSeenAt <= kWaitLease;
  }
  bool isAsleep() const { return state_.online && state_.presence == Presence::Asleep; }
  bool isFree() const { return !state_.online || isAsleep(); }
  bool isListening(Millis now) const { return isAsleep() && state_.listeningUntil > now; }
  bool isWokenBy(const Message& message) const;
  Reach reachOf(const Message& message, Millis now) const;

 private:
  void enter(Presence presence, const std::string& waitingFor, Millis now);

  AgentState state_;
};

}
