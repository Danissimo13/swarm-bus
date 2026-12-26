#pragma once

#include "domain/common.hpp"

namespace swarm {

struct AgentProfile {
  std::string name;
  std::string provider;
  std::string task;
  std::string worktree;
  std::string branch;

  bool operator==(const AgentProfile&) const = default;
};

struct AgentState {
  std::string id;
  std::string project;
  std::string key;
  AgentProfile profile;
  bool online = true;
  Millis joinedAt = 0;
  Millis lastSeenAt = 0;
  Sequence readUpTo = 0;
};

class Agent {
 public:
  static constexpr Millis kIdleLimit = 30 * kMinute;

  explicit Agent(AgentState state) : state_(std::move(state)) {}

  const AgentState& state() const { return state_; }
  const std::string& id() const { return state_.id; }

  void describe(const AgentProfile& profile);
  void seen(Millis now);
  void leave() { state_.online = false; }
  void readUpTo(Sequence sequence);
  bool isIdle(Millis now) const { return state_.online && now - state_.lastSeenAt > kIdleLimit; }

 private:
  AgentState state_;
};

}
