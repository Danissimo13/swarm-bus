#include "application/job_scheduler.hpp"

namespace swarm {

void JobScheduler::restore(std::vector<Job> jobs) {
  for (auto& job : jobs) queue_.restore(std::move(job));
}

Job JobScheduler::request(const JobRequest& request) {
  Job job{.id = "j" + std::to_string(context_.nextSequence()),
          .project = request.project,
          .agent = request.agent,
          .kind = request.kind,
          .label = request.label,
          .exclusiveKey = request.exclusiveKey,
          .weight = request.weight,
          .leaseLength = request.leaseLength,
          .heartbeatAt = context_.now(),
          .createdAt = context_.now()};
  const auto id = job.id;
  queue_.enqueue(std::move(job));
  startReady();
  const auto& queued = queue_.get(id);
  if (queued.status == JobStatus::Queued) {
    persist(queued);
    record(queued, "queued");
  }
  return queued;
}

Job JobScheduler::heartbeat(const std::string& jobId) {
  const auto before = queue_.get(jobId).status;
  const auto& job = queue_.heartbeat(jobId, context_.now());
  if (job.status != before) persist(job);
  return job;
}

Job JobScheduler::finish(const std::string& jobId, int exitCode) {
  const auto wasOpen = queue_.get(jobId).isOpen();
  const auto job = queue_.finish(jobId, exitCode, context_.now());
  persist(job);
  if (wasOpen) record(job, exitCode == 0 ? "finished" : "failed (exit " + std::to_string(exitCode) + ")");
  startReady();
  return job;
}

Job JobScheduler::cancel(const std::string& jobId) {
  const auto wasOpen = queue_.get(jobId).isOpen();
  const auto job = queue_.cancel(jobId, context_.now());
  if (wasOpen) {
    persist(job);
    record(job, "cancelled");
  }
  startReady();
  return job;
}

Job JobScheduler::prioritize(const std::string& jobId, int priority) {
  const auto job = queue_.prioritize(jobId, priority);
  persist(job);
  startReady();
  return job;
}

void JobScheduler::changeLimits(const MachineLimits& limits) {
  limits.validate();
  limitsStore_.save(limits);
  limits_ = limits;
  queue_.resize(limits.slots);
  startReady();
  context_.events.changed(kGlobalBus, "job");
}

void JobScheduler::tick() {
  const auto now = context_.now();
  if (now - lastTickAt_ > kSleepGap) graceUntil_ = now + kGraceAfterSleep;
  lastTickAt_ = now;
  load_ = probe_.measure();
  if (now >= graceUntil_) {
    for (const auto& job : queue_.expireSilent(now)) {
      persist(job);
      record(job, "expired without heartbeat");
    }
  }
  startReady();
}

void JobScheduler::prune() {
  Strings obsolete;
  for (const auto& [id, job] : queue_.all())
    if (!job.isOpen() && context_.now() - job.finishedAt > kKeepFinishedFor) obsolete.push_back(id);
  for (const auto& id : obsolete) {
    queue_.remove(id);
    context_.store.removeJob(id);
  }
}

void JobScheduler::startReady() {
  if (queue_.queued().empty()) return;
  for (const auto& job : queue_.startReady(!limits_.allows(load_), context_.now())) {
    persist(job);
    record(job, "started");
  }
}

void JobScheduler::persist(const Job& job) {
  context_.store.save(job);
  context_.events.changed(job.project, "job");
}

void JobScheduler::record(const Job& job, const std::string& action) {
  messages_.record(job.project, job.agent, action + " " + job.id + " `" + job.label + "`");
}

}
