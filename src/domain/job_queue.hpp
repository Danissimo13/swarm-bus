#pragma once

#include <map>

#include "domain/common.hpp"
#include "domain/heavy_command_policy.hpp"

namespace swarm {

enum class JobStatus { Queued, Running, Finished, Cancelled, Expired };

struct Job {
  std::string id;
  std::string project;
  std::string agent;
  JobKind kind = JobKind::Other;
  std::string label;
  std::string exclusiveKey;
  int weight = 1;
  int priority = 0;
  JobStatus status = JobStatus::Queued;
  int exitCode = 0;
  Millis leaseLength = 30 * kSecond;
  Millis heartbeatAt = 0;
  Millis createdAt = 0;
  Millis startedAt = 0;
  Millis finishedAt = 0;

  bool isOpen() const { return status == JobStatus::Queued || status == JobStatus::Running; }
};

class JobQueue {
 public:
  explicit JobQueue(int capacity) : capacity_(capacity) {}

  void restore(Job job);
  void remove(const std::string& id) { jobs_.erase(id); }

  void enqueue(Job job);
  const Job& heartbeat(const std::string& id, Millis now);
  const Job& finish(const std::string& id, int exitCode, Millis now);
  const Job& cancel(const std::string& id, Millis now);
  const Job& prioritize(const std::string& id, int priority);
  std::vector<Job> startReady(bool machineIsBusy, Millis now);
  std::vector<Job> expireSilent(Millis now);

  const Job& get(const std::string& id) const;
  const std::map<std::string, Job>& all() const { return jobs_; }
  std::vector<Job> queued() const;
  int positionOf(const std::string& id) const;
  int capacity() const { return capacity_; }
  void resize(int capacity) { capacity_ = capacity; }
  int usedSlots() const;

 private:
  Job& mutableJob(const std::string& id);
  bool isKeyBusy(const std::string& key) const;

  int capacity_;
  std::map<std::string, Job> jobs_;
};

}
