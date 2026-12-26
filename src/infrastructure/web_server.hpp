#pragma once

#include <memory>
#include <thread>

#include "infrastructure/command_router.hpp"
#include "infrastructure/event_hub.hpp"
#include "infrastructure/settings.hpp"

namespace swarm {

class WebServer {
 public:
  WebServer(CommandRouter& router, const EventHub& events, const Settings& settings);
  ~WebServer();

 private:
  struct Http;

  void serveAssets();
  void serveCommands();
  void serveEvents();

  CommandRouter& router_;
  const EventHub& events_;
  std::atomic<bool> stopping_ = false;
  std::unique_ptr<Http> http_;
  std::thread thread_;
};

std::string lanAddress();

}
