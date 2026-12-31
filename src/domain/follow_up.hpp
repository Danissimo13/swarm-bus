#pragma once

#include "domain/common.hpp"

namespace swarm {

struct FollowUp {
  static constexpr Millis kLongestDelay = kDay;

  std::string id;
  std::string project;
  std::string agent;
  std::string work;
  std::string peer;
  std::string text;
  Millis dueAt = 0;

  bool isDue(Millis now) const { return dueAt != 0 && now >= dueAt; }

  void validate(Millis now) const {
    if (work.empty() && peer.empty() && dueAt == 0) throw DomainError("Name a work, a peer or a number of minutes");
    if (peer == agent) throw DomainError("You cannot follow up on yourself");
    if (dueAt != 0 && (dueAt <= now || dueAt > now + kLongestDelay)) throw DomainError("Minutes must be between 1 and 1440");
  }
};

}
