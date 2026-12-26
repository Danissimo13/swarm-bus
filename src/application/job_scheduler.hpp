#pragma once

#include "application/agent_registry.hpp"
#include "domain/job_queue.hpp"

namespace swarm {

struct JobRequest {
  std::string project;
  std::string agent;
  JobKind kind = JobKind::Other;
  std::string label;
  std::string exclusiveKey;
  int weight = 1;
  Millis leaseLength = 30 * kSecond;
};

class JobScheduler {
 public:
  static constexpr Millis kKeepFinishedFor = kDay;
  static constexpr Millis kSleepGap = 15 * kSecond;
  static constexpr Millis kGraceAfterSleep = 30 * kSecond;

  JobScheduler(BusContext& context, MessageCenter& messages, LoadProbe& probe, LimitsStore& limitsStore,
               MachineLimits limits)
      : context_(context),
        messages_(messages),
        probe_(probe),
        limitsStore_(limitsStore),
        limits_(limits),
        queue_(limits.slots) {}

  void restore(std::vector<Job> jobs);

  Job request(const JobRequest& request);
  Job heartbeat(const std::string& jobId);
  Job finish(const std::string& jobId, int exitCode);
  Job cancel(const std::string& jobId);
  Job prioritize(const std::string& jobId, int priority);
  void changeLimits(const MachineLimits& limits);

  void tick();
  void prune();
  const JobQueue& queue() const { return queue_; }
  const MachineLimits& limits() const { return limits_; }
  const MachineLoad& load() const { return load_; }

 private:
  void startReady();
  void persist(const Job& job);
  void record(const Job& job, const std::string& action);

  BusContext& context_;
  MessageCenter& messages_;
  LoadProbe& probe_;
  LimitsStore& limitsStore_;
  MachineLimits limits_;
  MachineLoad load_;
  JobQueue queue_;
  Millis lastTickAt_ = 0;
  Millis graceUntil_ = 0;
};

}
