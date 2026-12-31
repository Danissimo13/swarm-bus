#include "application/correspondence.hpp"

#include <sstream>

namespace swarm {
namespace {

Strings namesIn(const std::string& list) {
  Strings names;
  std::istringstream stream(list);
  std::string name;
  while (std::getline(stream >> std::ws, name, ',')) {
    while (name.ends_with(' ')) name.pop_back();
    if (!name.empty()) names.push_back(name);
  }
  return names;
}

}

Receipt Correspondence::send(const Letter& letter) {
  const auto message = messages_.post(address(letter));
  return {message, recipientsOf(message)};
}

Message Correspondence::address(const Letter& letter) const {
  const bool byUser = letter.agent.empty();
  Message message{.bus = letter.bus,
                  .kind = byUser ? MessageKind::User : MessageKind::Agent,
                  .from = letter.agent,
                  .to = letter.to,
                  .text = letter.text,
                  .replyTo = letter.replyTo,
                  .expectsReply = letter.expectsReply};
  if (letter.replyTo != 0 && letter.to.empty()) {
    const auto& original = messages_.get(letter.replyTo);
    message.to = original.from.empty() ? kUser : original.from;
  }
  if (message.to == kTeam) {
    const auto team = works_.teamOf(letter.agent);
    message.to = team.id;
    message.audience = team.members;
  } else if (message.to.find(',') != std::string::npos) {
    addressToMany(message);
  } else if (!message.isBroadcast() && message.to != kUser) {
    message.bus = agents_.get(message.to).project;
  }
  const bool isPersonal = !message.isBroadcast() && (byUser || letter.replyTo != 0);
  message.urgency = letter.urgency.value_or(isPersonal ? Urgency::Wake : Urgency::Normal);
  if (!byUser && message.isUrgent() && message.isBroadcast() && message.bus == kGlobalBus)
    throw DomainError("Only the user may wake or interrupt the agents of all projects");
  return message;
}

void Correspondence::addressToMany(Message& message) const {
  message.audience = namesIn(message.to);
  if (message.audience.empty()) throw DomainError("Name at least one agent");
  message.bus = agents_.get(message.audience.front()).project;
  for (const auto& id : message.audience)
    if (agents_.get(id).project != message.bus) throw DomainError("Write to agents of different projects separately");
}

std::vector<Recipient> Correspondence::recipientsOf(const Message& message) const {
  std::vector<Recipient> recipients;
  for (const auto& agent : agents_.agentsOf(message.bus)) {
    const bool isNamed = message.to == agent.id || message.isInAudience(agent.id);
    if ((agent.online || isNamed) && message.isDeliverableTo(agent.id, agent.project))
      recipients.push_back({agent.id, agents_.reachOf(agent.id, message)});
  }
  return recipients;
}

}
