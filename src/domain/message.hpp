#pragma once

#include <algorithm>

#include "domain/common.hpp"

namespace swarm {

enum class MessageKind { User, Agent, Notice, Event };
enum class Urgency { Normal, Wake, Interrupt };

struct Message {
  Sequence id = 0;
  std::string bus;
  MessageKind kind = MessageKind::Event;
  std::string from;
  std::string to;
  Strings audience;
  std::string text;
  Sequence replyTo = 0;
  Millis at = 0;
  bool expectsReply = false;
  Urgency urgency = Urgency::Normal;

  bool isUrgent() const { return urgency != Urgency::Normal; }
  bool isBroadcast() const { return to.empty(); }

  bool isInAudience(const std::string& agentId) const {
    return std::find(audience.begin(), audience.end(), agentId) != audience.end();
  }

  bool isDeliverableTo(const std::string& agentId, const std::string& projectId) const {
    const bool sameBus = bus == projectId || bus == kGlobalBus;
    const bool addressed = isBroadcast() || to == agentId || isInAudience(agentId);
    return kind != MessageKind::Event && sameBus && addressed && from != agentId;
  }
};

}
