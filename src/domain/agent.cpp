#include "domain/agent.hpp"

#include <algorithm>

namespace swarm {
namespace {

void replaceIfGiven(std::string& target, const std::string& value) {
  if (!value.empty()) target = value;
}

}

void Agent::describe(const AgentProfile& profile) {
  replaceIfGiven(state_.profile.name, profile.name);
  replaceIfGiven(state_.profile.provider, profile.provider);
  replaceIfGiven(state_.profile.task, profile.task);
  replaceIfGiven(state_.profile.worktree, profile.worktree);
  replaceIfGiven(state_.profile.branch, profile.branch);
}

void Agent::seen(Millis now) {
  state_.online = true;
  state_.lastSeenAt = now;
}

void Agent::readUpTo(Sequence sequence) {
  state_.readUpTo = std::max(state_.readUpTo, sequence);
}

}
