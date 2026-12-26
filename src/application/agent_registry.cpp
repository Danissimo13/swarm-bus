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
  auto& project = entry->second;
  if (isNew || context_.now() - project.lastActiveAt > kMinute) {
    project.lastActiveAt = context_.now();
    context_.store.save(project);
  }
  if (isNew) context_.events.changed(kGlobalBus, "project");
  return project;
}

AgentState AgentRegistry::join(const JoinRequest& request) {
  const auto project = openProject(request.projectRoot, request.projectName).id;
  auto* agent = findExisting(request, project);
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
  const bool notable = !agent.state().online || context_.now() - agent.state().lastSeenAt > kMinute;
  agent.seen(context_.now());
  if (notable) persist(agent);
  return agent.state();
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
  std::vector<AgentState> retired;
  for (const auto& [id, agent] : agents_)
    if (agent.isIdle(context_.now())) retired.push_back(agent.state());
  for (const auto& agent : retired) leave(agent.id);
  return retired;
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

Agent* AgentRegistry::findExisting(const JoinRequest& request, const std::string& project) {
  for (auto& [id, agent] : agents_) {
    const bool sameKey = !request.key.empty() && agent.state().key == request.key;
    const bool sameId = id == request.agentId && agent.state().project == project;
    if (sameId || sameKey) return &agent;
  }
  return nullptr;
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
