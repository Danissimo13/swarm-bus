#include "domain/job_queue.hpp"

#include <algorithm>
#include <tuple>

namespace swarm {

void JobQueue::restore(Job job) {
  const auto id = job.id;
  jobs_.insert_or_assign(id, std::move(job));
}

void JobQueue::enqueue(Job job) {
  job.weight = std::max(1, job.weight);
  restore(std::move(job));
}

const Job& JobQueue::get(const std::string& id) const {
  const auto found = jobs_.find(id);
  if (found == jobs_.end()) throw DomainError("Unknown job: " + id);
  return found->second;
}

Job& JobQueue::mutableJob(const std::string& id) { return const_cast<Job&>(get(id)); }

const Job& JobQueue::heartbeat(const std::string& id, Millis now) {
  auto& job = mutableJob(id);
  job.heartbeatAt = now;
  if (job.status == JobStatus::Expired) {
    job.status = job.startedAt > 0 ? JobStatus::Running : JobStatus::Queued;
    job.finishedAt = 0;
  }
  return job;
}

const Job& JobQueue::finish(const std::string& id, int exitCode, Millis now) {
  auto& job = mutableJob(id);
  if (job.status == JobStatus::Cancelled) return job;
  job.status = JobStatus::Finished;
  job.exitCode = exitCode;
  job.finishedAt = now;
  return job;
}

const Job& JobQueue::cancel(const std::string& id, Millis now) {
  auto& job = mutableJob(id);
  if (!job.isOpen()) return job;
  job.status = JobStatus::Cancelled;
  job.finishedAt = now;
  return job;
}

const Job& JobQueue::prioritize(const std::string& id, int priority) {
  auto& job = mutableJob(id);
  job.priority = priority;
  return job;
}

std::vector<Job> JobQueue::queued() const {
  std::vector<Job> waiting;
  for (const auto& [id, job] : jobs_)
    if (job.status == JobStatus::Queued) waiting.push_back(job);
  std::sort(waiting.begin(), waiting.end(), [](const Job& a, const Job& b) {
    return std::make_tuple(-a.priority, a.createdAt, a.id) < std::make_tuple(-b.priority, b.createdAt, b.id);
  });
  return waiting;
}

int JobQueue::positionOf(const std::string& id) const {
  const auto waiting = queued();
  const auto found = std::find_if(waiting.begin(), waiting.end(), [&](const auto& job) { return job.id == id; });
  return found == waiting.end() ? 0 : static_cast<int>(found - waiting.begin()) + 1;
}

int JobQueue::usedSlots() const {
  int used = 0;
  for (const auto& [id, job] : jobs_)
    if (job.status == JobStatus::Running) used += std::min(job.weight, capacity_);
  return used;
}

bool JobQueue::isKeyBusy(const std::string& key) const {
  return !key.empty() && std::any_of(jobs_.begin(), jobs_.end(), [&](const auto& entry) {
    return entry.second.status == JobStatus::Running && entry.second.exclusiveKey == key;
  });
}

std::vector<Job> JobQueue::startReady(bool machineIsBusy, Millis now) {
  std::vector<Job> started;
  for (const auto& candidate : queued()) {
    if (isKeyBusy(candidate.exclusiveKey)) continue;
    const int used = usedSlots();
    const bool fits = used + std::min(candidate.weight, capacity_) <= capacity_;
    if (!fits || (machineIsBusy && used > 0)) break;
    auto& job = mutableJob(candidate.id);
    job.status = JobStatus::Running;
    job.startedAt = now;
    started.push_back(job);
  }
  return started;
}

std::vector<Job> JobQueue::expireSilent(Millis now) {
  std::vector<Job> expired;
  for (auto& [id, job] : jobs_) {
    if (!job.isOpen() || now - job.heartbeatAt <= job.leaseLength) continue;
    job.status = JobStatus::Expired;
    job.finishedAt = now;
    expired.push_back(job);
  }
  return expired;
}

}
