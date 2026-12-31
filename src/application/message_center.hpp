#pragma once

#include <map>

#include "application/bus_context.hpp"

namespace swarm {

class MessageCenter {
 public:
  static constexpr std::size_t kKeptPerBus = 500;
  static constexpr Millis kKeptFor = 7 * kDay;
  static constexpr Millis kGuidanceLifetime = kDay;
  static constexpr std::size_t kGuidanceLimit = 5;

  explicit MessageCenter(BusContext& context) : context_(context) {}

  void restore(std::vector<Message> messages);
  Message post(Message message);
  void notify(const std::string& bus, const std::string& agentId, const std::string& text,
              Urgency urgency = Urgency::Normal);
  void record(const std::string& bus, const std::string& agentId, const std::string& text);

  std::vector<Message> unreadFor(const AgentState& agent) const;
  const Message& get(Sequence id) const;
  std::vector<Message> recentUserGuidance(const std::string& project) const;
  std::vector<Message> historyOf(const std::string& bus, std::size_t limit) const;
  Sequence lastId() const { return messages_.empty() ? 0 : messages_.rbegin()->first; }
  void prune();

 private:
  BusContext& context_;
  std::map<Sequence, Message> messages_;
};

}
