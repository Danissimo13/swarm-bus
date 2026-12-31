#include "application/agent_registry.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>

namespace swarm {
namespace {

std::string slugOf(const std::string& text) {
  std::string slug;
  for (const unsigned char c : text) {
    if (std::isalnum(c)) slug.push_back(static_cast<char>(std::tolower(c)));
    else if (!slug.empty() && slug.back() != '-') slug.push_back('-');
    if (slug.size() >= 24) break;
  }
  while (slug.ends_with('-')) slug.pop_back();
  return slug;
}

std::string stableHash(const std::string& text) {
  std::uint64_t hash = 1469598103934665603ull;
  for (const unsigned char c : text) hash = (hash ^ c) * 1099511628211ull;
  char buffer[17];
  std::snprintf(buffer, sizeof buffer, "%08llx", static_cast<unsigned long long>(hash & 0xffffffffull));
  return buffer;
}

}

bool Inbox::hasUserMessage() const {
  return std::any_of(messages.begin(), messages.end(),
                     [](const auto& message) { return message.kind == MessageKind::User; });
}

void AgentRegistry::restore(std::vector<Project> projects, std::vector<AgentState> agents) {
  for (auto& project : projects) projects_.emplace(project.id, project);
  for (auto& agent : agents) agents_.emplace(agent.id, Agent(agent));
}

Project AgentRegistry::openProject(const std::string& root, const std::string& name) {
  if (root.empty()) throw DomainError("Project root is required");
  const auto slug = slugOf(name);
  const auto id = (slug.empty() ? "project" : slug) + "-" + stableHash(root);
  auto [entry, isNew] = projects_.try_emplace(id, Project{id, name, root, 0});
  markActive(entry->second);
  if (isNew) context_.events.changed(kGlobalBus, "project");
  return entry->second;
}

void AgentRegistry::markActive(Project& project) {
  if (context_.now() - project.lastActiveAt <= kMinute) return;
  project.lastActiveAt = context_.now();
  context_.store.save(project);
}

void AgentRegistry::forgetProject(const std::string& id) {
  if (!projects_.contains(id)) throw DomainError("Unknown project: " + id);
  const auto members = agentsOf(id);
  if (std::any_of(members.begin(), members.end(), [](const auto& agent) { return agent.online; }))
    throw DomainError("Agents are still online in this project");
  for (const auto& agent : members) {
    agents_.erase(agent.id);
    context_.store.removeAgent(agent.id);
  }
  projects_.erase(id);
  context_.store.removeProject(id);
  context_.events.changed(kGlobalBus, "project");
}

std::string AgentRegistry::projectAt(const std::string& root) const {
  const auto found = std::find_if(projects_.begin(), projects_.end(),
                                  [&](const auto& entry) { return entry.second.root == root; });
  return found == projects_.end() ? kGlobalBus : found->first;
}

AgentState AgentRegistry::join(const JoinRequest& request) {
  auto* agent = findExisting(request);
  const auto project = agent ? agent->state().project : projectFor(request);
  markActive(projects_.at(project));
  const bool wasOnline = agent && agent->state().online;
  if (!agent) {
    AgentState state{.id = newAgentId(request.profile),
                     .project = project,
                     .key = request.key,
                     .joinedAt = context_.now(),
                     .readUpTo = messages_.lastId()};
    agent = &agents_.emplace(state.id, Agent(state)).first->second;
  }
  const auto profileBefore = agent->state().profile;
  agent->describe(request.profile);
  if (wasOnline && agent->state().profile == profileBefore) return touch(agent->id());
  agent->seen(context_.now());
  persist(*agent);
  if (!wasOnline) messages_.record(project, agent->id(), "joined");
  return agent->state();
}

AgentState AgentRegistry::leave(const std::string& agentId) {
  auto& agent = mutableAgent(agentId);
  if (!agent.state().online) return agent.state();
  agent.leave();
  persist(agent);
  messages_.record(agent.state().project, agentId, "left");
  return agent.state();
}

AgentState AgentRegistry::touch(const std::string& agentId) {
  auto& agent = mutableAgent(agentId);
  const bool notable = !agent.state().online || agent.state().presence != Presence::Working ||
                       context_.now() - agent.state().lastSeenAt > kMinute;
  agent.seen(context_.now());
  if (notable) persist(agent);
  return agent.state();
}

void AgentRegistry::keepAlive(const std::string& agentId) { mutableAgent(agentId).keepAlive(context_.now()); }

void AgentRegistry::waitFor(const std::string& agentId, const std::string& awaited) {
  auto& agent = mutableAgent(agentId);
  const auto before = agent.state();
  agent.waitFor(awaited, context_.now());
  if (before.presence != Presence::Waiting || before.waitingFor != awaited) persist(agent);
}

AgentState AgentRegistry::fallAsleep(const std::string& agentId) {
  auto& agent = mutableAgent(agentId);
  agent.fallAsleep(context_.now());
  persist(agent);
  return agent.state();
}

Standby AgentRegistry::standBy(const std::string& key) {
  auto* agent = findByKey(key);
  if (!agent || !agent->isAsleep()) return {};
  const bool wasListening = agent->isListening(context_.now());
  agent->listen(context_.now());
  if (!wasListening) persist(*agent);
  Standby standby{.agent = agent->id(), .asleep = true, .since = agent->state().presenceSince};
  const auto unread = messages_.unreadFor(agent->state());
  if (std::any_of(unread.begin(), unread.end(), [&](const auto& message) { return agent->isWokenBy(message); })) {
    agent->wake(context_.now());
    standby.inbox = readInbox(agent->id());
  }
  return standby;
}

void AgentRegistry::hearFromUser(const std::string& agentId) {
  auto& agent = mutableAgent(agentId);
  if (agent.state().wakesInRow == 0) return;
  agent.hearFromUser();
  persist(agent);
}

bool AgentRegistry::isFree(const std::string& agentId) const {
  get(agentId);
  return agents_.at(agentId).isFree();
}

bool AgentRegistry::isListening(const std::string& agentId) const {
  get(agentId);
  return agents_.at(agentId).isListening(context_.now());
}

bool AgentRegistry::isAwaiting(const std::string& agentId, const std::string& awaited) const {
  auto current = agentId;
  for (std::size_t step = 0; step < agents_.size(); ++step) {
    const auto agent = agents_.find(current);
    if (agent == agents_.end() || !agent->second.isWaiting(context_.now())) return false;
    current = agent->second.state().waitingFor;
    if (current == awaited) return true;
  }
  return false;
}

Reach AgentRegistry::reachOf(const std::string& agentId, const Message& message) const {
  get(agentId);
  return agents_.at(agentId).reachOf(message, context_.now());
}

Inbox AgentRegistry::readInbox(const std::string& agentId) {
  auto inbox = peekInbox(agentId);
  if (inbox.messages.empty()) return inbox;
  auto& agent = mutableAgent(agentId);
  agent.readUpTo(inbox.messages.back().id);
  persist(agent);
  return inbox;
}

Inbox AgentRegistry::peekInbox(const std::string& agentId) const { return {messages_.unreadFor(get(agentId))}; }

const AgentState& AgentRegistry::get(const std::string& agentId) const {
  const auto found = agents_.find(agentId);
  if (found == agents_.end()) throw DomainError("Unknown agent: " + agentId + ". Join the bus first");
  return found->second.state();
}

Agent& AgentRegistry::mutableAgent(const std::string& agentId) {
  get(agentId);
  return agents_.find(agentId)->second;
}

std::string AgentRegistry::displayName(const std::string& agentId) const {
  const auto found = agents_.find(agentId);
  if (found == agents_.end() || found->second.state().profile.name.empty()) return agentId;
  return found->second.state().profile.name + " (" + agentId + ")";
}

std::vector<AgentState> AgentRegistry::agentsOf(const std::string& project) const {
  std::vector<AgentState> members;
  for (const auto& [id, agent] : agents_)
    if (project == kGlobalBus || agent.state().project == project) members.push_back(agent.state());
  return members;
}

std::vector<AgentState> AgentRegistry::retireIdle() {
  std::vector<AgentState> idle;
  for (const auto& [id, agent] : agents_)
    if (agent.isIdle(context_.now())) idle.push_back(agent.state());
  for (const auto& agent : idle)
    if (!mutableAgent(agent.id).isListening(context_.now())) leave(agent.id);
  return idle;
}

void AgentRegistry::prune() {
  std::erase_if(agents_, [&](const auto& entry) {
    const auto& agent = entry.second.state();
    const bool forgotten = !agent.online && context_.now() - agent.lastSeenAt > kForgetOfflineAfter;
    if (forgotten) context_.store.removeAgent(agent.id);
    return forgotten;
  });
  std::erase_if(projects_, [&](const auto& entry) {
    const bool forgotten = context_.now() - entry.second.lastActiveAt > kForgetProjectAfter;
    if (forgotten) context_.store.removeProject(entry.first);
    return forgotten;
  });
}

Agent* AgentRegistry::findExisting(const JoinRequest& request) {
  const auto known = agents_.find(request.agentId);
  return known != agents_.end() ? &known->second : findByKey(request.key);
}

Agent* AgentRegistry::findByKey(const std::string& key) {
  if (key.empty()) return nullptr;
  const auto found = std::find_if(agents_.begin(), agents_.end(),
                                  [&](const auto& entry) { return entry.second.state().key == key; });
  return found == agents_.end() ? nullptr : &found->second;
}

std::string AgentRegistry::projectFor(const JoinRequest& request) {
  if (const auto* parent = findByKey(request.parentKey)) return parent->state().project;
  return openProject(request.projectRoot, request.projectName).id;
}

std::string AgentRegistry::newAgentId(const AgentProfile& profile) {
  const auto slug = slugOf(profile.name.empty() ? profile.provider : profile.name);
  return (slug.empty() ? "agent" : slug) + "-" + std::to_string(context_.nextSequence());
}

void AgentRegistry::persist(const Agent& agent) {
  context_.store.save(agent.state());
  context_.events.changed(agent.state().project, "agent");
}

}
