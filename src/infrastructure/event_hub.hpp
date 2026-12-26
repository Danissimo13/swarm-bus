#pragma once

#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>

#include "application/ports.hpp"

namespace swarm {

struct BusEvent {
  Sequence number = 0;
  std::string bus;
  std::string topic;
};

class EventHub : public EventPublisher {
 public:
  explicit EventHub(const std::string& endpoint);
  ~EventHub() override;

  void changed(const std::string& bus, const std::string& topic) override;
  Sequence lastNumber() const;
  std::vector<BusEvent> waitAfter(Sequence number, Millis timeout) const;

 private:
  static constexpr std::size_t kRecentLimit = 256;

  struct Publisher;

  mutable std::mutex mutex_;
  mutable std::condition_variable arrived_;
  std::unique_ptr<Publisher> publisher_;
  std::deque<BusEvent> recent_;
  Sequence lastNumber_ = 0;
};

}
