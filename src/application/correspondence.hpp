#pragma once

#include "application/work_coordinator.hpp"

namespace swarm {

struct Letter {
  std::string agent;
  std::string bus;
  std::string to;
  std::string text;
  Sequence replyTo = 0;
  bool expectsReply = false;
  std::optional<Urgency> urgency;
};

struct Recipient {
  std::string id;
  Reach reach = Reach::Never;
};

struct Receipt {
  Message message;
  std::vector<Recipient> recipients;
};

class Correspondence {
 public:
  static constexpr auto kTeam = "team";
  static constexpr auto kUser = "user";

  Correspondence(AgentRegistry& agents, WorkCoordinator& works, MessageCenter& messages)
      : agents_(agents), works_(works), messages_(messages) {}

  Receipt send(const Letter& letter);

 private:
  Message address(const Letter& letter) const;
  void addressToMany(Message& message) const;
  std::vector<Recipient> recipientsOf(const Message& message) const;

  AgentRegistry& agents_;
  WorkCoordinator& works_;
  MessageCenter& messages_;
};

}
