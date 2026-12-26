#pragma once

#include "application/work_coordinator.hpp"
#include "domain/proposal.hpp"

namespace swarm {

struct ProposalRequest {
  std::string agent;
  std::string work;
  std::string partnerWork;
  std::string title;
  std::string text;
  Strings paths;
};

struct ProposalAnswer {
  std::string agent;
  std::string proposal;
  bool accepted = false;
  std::string text;
  Strings paths;
};

class Cooperation {
 public:
  static constexpr Millis kKeepSettledFor = kDay;

  Cooperation(BusContext& context, AgentRegistry& agents, WorkCoordinator& works, MessageCenter& messages)
      : context_(context), agents_(agents), works_(works), messages_(messages) {}

  void restore(std::vector<Proposal> proposals);
  Proposal propose(const ProposalRequest& request);
  Proposal answer(const ProposalAnswer& answer);
  std::vector<Proposal> pendingIn(const std::string& project) const;
  void withdrawObsolete();
  void prune();

 private:
  Proposal& mutableProposal(const std::string& id);
  std::string workWaitingFor(const std::string& agent, const std::string& target) const;
  bool isObsolete(const Proposal& proposal) const;
  void persist(const Proposal& proposal);

  BusContext& context_;
  AgentRegistry& agents_;
  WorkCoordinator& works_;
  MessageCenter& messages_;
  std::map<std::string, Proposal> proposals_;
};

}
