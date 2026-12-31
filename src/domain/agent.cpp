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
  enter(Presence::Working, "", now);
}

void Agent::waitFor(const std::string& agentId, Millis now) {
  seen(now);
  enter(Presence::Waiting, agentId, now);
}

void Agent::fallAsleep(Millis now) {
  seen(now);
  enter(Presence::Asleep, "", now);
}

void Agent::wake(Millis now) {
  seen(now);
  ++state_.wakesInRow;
}

void Agent::enter(Presence presence, const std::string& waitingFor, Millis now) {
  if (state_.presence != presence) state_.presenceSince = now;
  state_.presence = presence;
  state_.waitingFor = waitingFor;
}

bool Agent::isWokenBy(const Message& message) const {
  if (!message.isUrgent()) return false;
  return message.kind == MessageKind::User || state_.wakesInRow < kMaxWakesInRow;
}

Reach Agent::reachOf(const Message& message, Millis now) const {
  if (!state_.online) return Reach::Never;
  if (isWaiting(now)) return Reach::Now;
  if (!isAsleep()) return Reach::AfterStep;
  if (!isListening(now)) return Reach::WhenContinued;
  return isWokenBy(message) ? Reach::Waking : Reach::WhenAwake;
}

void Agent::readUpTo(Sequence sequence) {
  state_.readUpTo = std::max(state_.readUpTo, sequence);
}

}
