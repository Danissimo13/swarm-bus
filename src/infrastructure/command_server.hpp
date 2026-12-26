#pragma once

#include <memory>

#include "infrastructure/command_router.hpp"

namespace swarm {

class CommandServer {
 public:
  CommandServer(CommandRouter& router, const std::string& endpoint);
  ~CommandServer();

  void serveFor(Millis timeout);

 private:
  struct Socket;

  CommandRouter& router_;
  std::unique_ptr<Socket> socket_;
};

}
