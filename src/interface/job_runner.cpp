#include "interface/job_runner.hpp"

#include <csignal>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <iostream>
#include <optional>
#include <thread>

#include "infrastructure/project_locator.hpp"
#include "infrastructure/system.hpp"

namespace swarm {
namespace {

constexpr Millis kHeartbeatInterval = 5 * kSecond;
constexpr Millis kSignalCheckInterval = 200;
constexpr int kInterruptedExitCode = 130;
constexpr int kCancelledExitCode = 143;
constexpr auto kInsideJob = "SWARM_BUS_JOB";

volatile std::sig_atomic_t interrupted = 0;

void onSignal(int) { interrupted = 1; }

void markInsideJob(const std::string& id) {
#ifdef _WIN32
  _putenv_s(kInsideJob, id.c_str());
#else
  setenv(kInsideJob, id.c_str(), 1);
#endif
}

std::string defaultKey(const RunOptions& options, const ProjectLocation& location) {
  if (options.kind == JobKind::Deploy) return "deploy:" + location.root;
  if (options.kind == JobKind::Build) return "build:" + location.worktree;
  return {};
}

std::optional<Json> tryCall(const BusClient& client, const std::string& method, const Json& params) {
  try {
    return client.call(method, params);
  } catch (const std::exception&) {
    return std::nullopt;
  }
}

int runChild(const std::vector<std::string>& command, const std::function<bool()>& shouldStop) {
  ChildProcess child(command);
  bool terminated = false;
  int exitCode = 0;
  while (!child.waitFor(kSignalCheckInterval, exitCode)) {
    if (terminated || !shouldStop()) continue;
    child.terminate();
    terminated = true;
  }
  return terminated && exitCode == 0 ? kCancelledExitCode : exitCode;
}

int runUncoordinated(const RunOptions& options) {
  std::cerr << "[swarm-bus] bus is not reachable, running without a slot\n";
  return runChild(options.command, [] { return interrupted != 0; });
}

class JobLease {
 public:
  JobLease(const BusClient& client, const Json& job) : client_(client), job_(job) {}

  const Json& job() const { return job_; }
  std::string id() const { return job_.at("id"); }
  JobStatus status() const { return job_.at("status").get<JobStatus>(); }

  void refresh() {
    refreshedAt_ = clock_.now();
    if (const auto job = tryCall(client_, "job.heartbeat", {{"job", id()}})) job_ = *job;
  }

  void refreshIfDue() {
    if (clock_.now() - refreshedAt_ >= kHeartbeatInterval) refresh();
  }

 private:
  const BusClient& client_;
  SystemClock clock_;
  Json job_;
  Millis refreshedAt_ = 0;
};

void reportPosition(const Json& job, int& reported) {
  const int position = job.value("position", 0);
  if (position == reported || position == 0) return;
  reported = position;
  std::cerr << "[swarm-bus] " << job.value("id", "") << " waits for a machine slot, position " << position << "\n";
}

bool waitForSlot(const BusClient& client, JobLease& lease) {
  BusEvents events(client);
  int reported = 0;
  while (lease.status() == JobStatus::Queued && !interrupted) {
    reportPosition(lease.job(), reported);
    events.waitForChange(kSecond);
    lease.refresh();
  }
  return lease.status() == JobStatus::Running && !interrupted;
}

}

Json jobRequest(const RunOptions& options) {
  const auto location = locateProject(std::filesystem::current_path());
  return {{"root", location.root},
          {"projectName", location.name},
          {"agent", options.agent},
          {"kind", options.kind},
          {"label", options.label.empty() ? shellLine(options.command) : options.label},
          {"exclusiveKey", options.exclusiveKey.empty() ? defaultKey(options, location) : options.exclusiveKey},
          {"weight", options.weight}};
}

int runAsJob(const BusClient& client, const RunOptions& options) {
  std::signal(SIGINT, onSignal);
  std::signal(SIGTERM, onSignal);
  if (std::getenv(kInsideJob)) return runChild(options.command, [] { return interrupted != 0; });

  std::optional<Json> job;
  try {
    client.ensureDaemon();
    job = client.call("job.request", jobRequest(options));
  } catch (const std::exception&) {
    return runUncoordinated(options);
  }

  JobLease lease(client, *job);
  if (!waitForSlot(client, lease)) {
    tryCall(client, "job.cancel", {{"job", lease.id()}});
    std::cerr << "[swarm-bus] " << lease.id() << " was cancelled before it started\n";
    return interrupted ? kInterruptedExitCode : kCancelledExitCode;
  }

  markInsideJob(lease.id());
  const int exitCode = runChild(options.command, [&] {
    lease.refreshIfDue();
    return interrupted || lease.status() == JobStatus::Cancelled;
  });
  if (lease.status() == JobStatus::Cancelled) std::cerr << "[swarm-bus] " << lease.id() << " was cancelled by the user\n";
  tryCall(client, "job.finish", {{"job", lease.id()}, {"exitCode", exitCode}});
  return exitCode;
}

}
