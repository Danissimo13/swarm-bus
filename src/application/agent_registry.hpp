#pragma once

#include <map>

#include "application/message_center.hpp"

namespace swarm {

struct JoinRequest {
  std::string projectRoot;
  std::string projectName;
  std::string agentId;
  std::string key;
  AgentProfile profile;
};

struct Inbox {
  std::vector<Message> messages;
  bool hasUserMessage() const;
};

class AgentRegistry {
 public:
  static constexpr Millis kForgetOfflineAfter = kDay;
  static constexpr Millis kForgetProjectAfter = 30 * kDay;

  AgentRegistry(BusContext& context, MessageCenter& messages) : context_(context), messages_(messages) {}

  void restore(std::vector<Project> projects, std::vector<AgentState> agents);

  Project openProject(const std::string& root, const std::string& name);
  AgentState join(const JoinRequest& request);
  AgentState leave(const std::string& agentId);
  AgentState touch(const std::string& agentId);
  Inbox readInbox(const std::string& agentId);
  Inbox peekInbox(const std::string& agentId) const;

  const AgentState& get(const std::string& agentId) const;
  bool knows(const std::string& agentId) const { return agents_.contains(agentId); }
  bool isOnline(const std::string& agentId) const { return knows(agentId) && get(agentId).online; }
  std::string displayName(const std::string& agentId) const;
  std::vector<AgentState> agentsOf(const std::string& project) const;
  const std::map<std::string, Project>& projects() const { return projects_; }

  std::vector<AgentState> retireIdle();
  void prune();

 private:
  Agent& mutableAgent(const std::string& agentId);
  Agent* findExisting(const JoinRequest& request, const std::string& project);
  std::string newAgentId(const AgentProfile& profile);
  void persist(const Agent& agent);

  BusContext& context_;
  MessageCenter& messages_;
  std::map<std::string, Project> projects_;
  std::map<std::string, Agent> agents_;
};

}
