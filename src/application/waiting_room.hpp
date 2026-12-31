#pragma once

#include "application/work_coordinator.hpp"

namespace swarm {

enum class WaitOutcome { Pending, Message, WorkMayStart, WorkFinished, PeerFree, PeerLeft, MutualWait };

struct WaitRequest {
  std::string agent;
  std::string work;
  std::string peer;
  Sequence question = 0;
};

struct WaitReport {
  WaitOutcome outcome = WaitOutcome::Pending;
  std::string awaited;
  Inbox inbox;
};

class WaitingRoom {
 public:
  WaitingRoom(BusContext& context, AgentRegistry& agents, WorkCoordinator& works, MessageCenter& messages)
      : context_(context), agents_(agents), works_(works), messages_(messages) {}

  void restore(std::vector<FollowUp> followUps);

  WaitReport await(const WaitRequest& request);
  FollowUp schedule(FollowUp followUp);
  void remindDue();

 private:
  std::string awaitedAgent(const WaitRequest& request) const;
  WaitOutcome outcomeOf(const WaitRequest& request) const;
  bool isStuckWith(const std::string& awaited, const std::string& agent) const;
  std::string newsFor(const FollowUp& followUp) const;

  BusContext& context_;
  AgentRegistry& agents_;
  WorkCoordinator& works_;
  MessageCenter& messages_;
  std::map<std::string, FollowUp> followUps_;
};

}
