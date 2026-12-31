#include "application/message_center.hpp"

#include <algorithm>

namespace swarm {

void MessageCenter::restore(std::vector<Message> messages) {
  for (auto& message : messages) messages_.emplace(message.id, std::move(message));
}

Message MessageCenter::post(Message message) {
  if (message.text.empty()) throw DomainError("Message text is empty");
  message.id = context_.nextSequence();
  message.at = context_.now();
  messages_.emplace(message.id, message);
  context_.store.save(message);
  context_.events.changed(message.bus, "message");
  return message;
}

void MessageCenter::notify(const std::string& bus, const std::string& agentId, const std::string& text, Urgency urgency) {
  post({.bus = bus, .kind = MessageKind::Notice, .to = agentId, .text = text, .urgency = urgency});
}

void MessageCenter::record(const std::string& bus, const std::string& agentId, const std::string& text) {
  post({.bus = bus, .kind = MessageKind::Event, .from = agentId, .text = text});
}

std::vector<Message> MessageCenter::unreadFor(const AgentState& agent) const {
  std::vector<Message> unread;
  for (auto it = messages_.upper_bound(agent.readUpTo); it != messages_.end(); ++it)
    if (it->second.isDeliverableTo(agent.id, agent.project)) unread.push_back(it->second);
  return unread;
}

const Message& MessageCenter::get(Sequence id) const {
  const auto found = messages_.find(id);
  if (found == messages_.end()) throw DomainError("Unknown message: #" + std::to_string(id));
  return found->second;
}

std::vector<Message> MessageCenter::recentUserGuidance(const std::string& project) const {
  std::vector<Message> guidance;
  const auto oldest = context_.now() - kGuidanceLifetime;
  for (auto it = messages_.rbegin(); it != messages_.rend() && guidance.size() < kGuidanceLimit; ++it) {
    const auto& message = it->second;
    const bool inScope = message.bus == project || message.bus == kGlobalBus;
    if (message.kind == MessageKind::User && message.isBroadcast() && inScope && message.at >= oldest)
      guidance.push_back(message);
  }
  std::reverse(guidance.begin(), guidance.end());
  return guidance;
}

std::vector<Message> MessageCenter::historyOf(const std::string& bus, std::size_t limit) const {
  std::vector<Message> history;
  for (auto it = messages_.rbegin(); it != messages_.rend() && history.size() < limit; ++it)
    if (bus == kGlobalBus || it->second.bus == bus) history.push_back(it->second);
  std::reverse(history.begin(), history.end());
  return history;
}

void MessageCenter::prune() {
  std::map<std::string, std::size_t> kept;
  std::vector<Sequence> obsolete;
  const auto oldest = context_.now() - kKeptFor;
  for (auto it = messages_.rbegin(); it != messages_.rend(); ++it)
    if (++kept[it->second.bus] > kKeptPerBus || it->second.at < oldest) obsolete.push_back(it->first);
  for (const auto id : obsolete) {
    messages_.erase(id);
    context_.store.removeMessage(id);
  }
}

}
