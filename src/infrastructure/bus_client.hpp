#pragma once

#include <memory>

#include "infrastructure/serialization.hpp"
#include "infrastructure/settings.hpp"

namespace swarm {

class BusUnavailable : public std::runtime_error {
 public:
  BusUnavailable() : std::runtime_error("swarm-bus daemon is not reachable") {}
};

class BusClient {
 public:
  explicit BusClient(Settings settings);
  ~BusClient();

  Json call(const std::string& method, const Json& params = Json::object(), Millis timeout = 5 * kSecond) const;
  bool isDaemonRunning() const;
  void ensureDaemon() const;
  const Settings& settings() const { return settings_; }

 private:
  friend class BusEvents;
  struct Connection;

  Settings settings_;
  std::unique_ptr<Connection> connection_;
};

class BusEvents {
 public:
  explicit BusEvents(const BusClient& client);
  ~BusEvents();

  bool waitForChange(Millis timeout);

 private:
  struct Subscription;
  std::unique_ptr<Subscription> subscription_;
};

}
