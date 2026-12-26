#include "infrastructure/event_hub.hpp"

#include <chrono>
#include <zmq.hpp>

namespace swarm {

struct EventHub::Publisher {
  zmq::context_t context{1};
  zmq::socket_t socket{context, zmq::socket_type::pub};
};

EventHub::EventHub(const std::string& endpoint) : publisher_(std::make_unique<Publisher>()) {
  publisher_->socket.set(zmq::sockopt::linger, 0);
  publisher_->socket.bind(endpoint);
}

EventHub::~EventHub() = default;

void EventHub::changed(const std::string& bus, const std::string& topic) {
  const std::lock_guard lock(mutex_);
  recent_.push_back({++lastNumber_, bus, topic});
  if (recent_.size() > kRecentLimit) recent_.pop_front();
  publisher_->socket.send(zmq::buffer(bus), zmq::send_flags::sndmore | zmq::send_flags::dontwait);
  publisher_->socket.send(zmq::buffer(topic), zmq::send_flags::dontwait);
  arrived_.notify_all();
}

Sequence EventHub::lastNumber() const {
  const std::lock_guard lock(mutex_);
  return lastNumber_;
}

std::vector<BusEvent> EventHub::waitAfter(Sequence number, Millis timeout) const {
  std::unique_lock lock(mutex_);
  arrived_.wait_for(lock, std::chrono::milliseconds(timeout), [&] { return lastNumber_ > number; });
  std::vector<BusEvent> events;
  for (const auto& event : recent_)
    if (event.number > number) events.push_back(event);
  return events;
}

}
