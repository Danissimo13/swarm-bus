#pragma once

#include <atomic>
#include <functional>
#include <map>
#include <mutex>

#include "application/cooperation.hpp"
#include "application/correspondence.hpp"
#include "application/job_scheduler.hpp"
#include "application/notebook.hpp"
#include "application/waiting_room.hpp"
#include "infrastructure/serialization.hpp"

namespace swarm {

class CommandRouter {
 public:
  CommandRouter(BusStore& store, EventPublisher& events, const Clock& clock, LoadProbe& probe,
                LimitsStore& limitsStore, const MachineLimits& limits, std::string token);

  Json handle(const Json& request);
  bool accepts(const std::string& token) const;
  void tick();
  bool isStopRequested() const { return stopRequested_; }

 private:
  using Handler = std::function<Json(const Json&)>;

  void registerProjectCommands();
  void registerAgentCommands();
  void registerMessageCommands();
  void registerWaitingCommands();
  void registerWorkCommands();
  void registerCooperationCommands();
  void registerJobCommands();
  void registerMachineCommands();
  void registerDaemonCommands();

  std::string targetBus(const Json& params);
  std::string projectOfJob(const Json& params) const;
  Json describe(const BoardChange& change) const;
  Json describe(const Message& message) const;
  Json describe(const Job& job) const;
  Json describe(const AgentState& agent) const;
  Json describe(const Inbox& inbox) const;
  Json machine() const;
  Json overview() const;
  Json snapshot(const std::string& bus) const;
  Json briefing(const std::string& agentId) const;

  std::mutex mutex_;
  std::string token_;
  BusContext context_;
  MessageCenter messages_;
  AgentRegistry agents_;
  WorkCoordinator works_;
  Cooperation cooperation_;
  Correspondence correspondence_;
  WaitingRoom waitingRoom_;
  Notebook notebook_;
  JobScheduler jobs_;
  std::map<std::string, Handler> handlers_;
  std::atomic<bool> stopRequested_ = false;
  Millis prunedAt_ = 0;
};

}
