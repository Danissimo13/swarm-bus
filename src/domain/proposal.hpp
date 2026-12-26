#pragma once

#include "domain/common.hpp"

namespace swarm {

enum class ProposalStatus { Pending, Accepted, Declined, Withdrawn };

struct Proposal {
  std::string id;
  std::string project;
  std::string work;
  std::string from;
  std::string to;
  std::string partnerWork;
  std::string title;
  std::string text;
  Strings paths;
  ProposalStatus status = ProposalStatus::Pending;
  Millis at = 0;

  bool isPending() const { return status == ProposalStatus::Pending; }

  void settle(ProposalStatus outcome) {
    if (!isPending()) throw DomainError("Proposal " + id + " is already settled");
    status = outcome;
  }
};

}
