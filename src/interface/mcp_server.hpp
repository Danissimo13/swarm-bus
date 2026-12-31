#pragma once

#include <atomic>
#include <functional>
#include <iosfwd>
#include <map>
#include <mutex>
#include <set>

#include "infrastructure/bus_client.hpp"

namespace swarm {

class McpServer {
 public:
  McpServer(const BusClient& client, std::istream& input, std::ostream& output);

  void run();

 private:
  struct Tool {
    std::string description;
    Json schema;
    std::function<std::string(const Json&)> execute;
  };

  void registerSessionTools();
  void registerWorkTools();
  void registerCooperationTools();
  void registerMessageTools();
  void registerSlotTools();

  void dispatch(const Json& request);
  Json respondTo(const std::string& method, const Json& params);
  Json callTool(const Json& params);
  void send(const Json& message);

  std::string execute(const std::string& method, const Json& arguments,
                      const std::function<std::string(const Json&)>& describe);
  std::string agentOf(const Json& arguments);
  std::string unreadFor(const std::string& agent);
  std::string join(const Json& arguments);
  std::string waitForNews(const Json& arguments);
  std::string ask(const Json& arguments);
  std::string waitUntilSettled(const Json& wait, const Json& arguments);
  std::string acquireSlot(const Json& arguments);
  std::string releaseSlot(const Json& arguments);
  void keepSlotsAlive();
  void leaveAll();

  const BusClient& client_;
  std::istream& input_;
  std::ostream& output_;
  std::mutex outputMutex_;
  std::mutex sessionMutex_;
  std::set<std::string> ownAgents_;
  std::map<std::string, Millis> heldSlots_;
  std::map<std::string, Tool> tools_;
  std::atomic<bool> closing_ = false;
};

}
