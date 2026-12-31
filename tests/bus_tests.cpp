#include <algorithm>
#include <filesystem>
#include <thread>

#include "check.hpp"
#include "infrastructure/bus_client.hpp"
#include "infrastructure/daemon.hpp"
#include "interface/hook_handler.hpp"

using namespace swarm;

namespace {

namespace fs = std::filesystem;

void useTemporaryHome(const fs::path& home) {
  fs::remove_all(home);
#ifdef _WIN32
  _putenv_s("SWARM_BUS_HOME", home.string().c_str());
#else
  setenv("SWARM_BUS_HOME", home.c_str(), 1);
#endif
}

Settings testSettings() {
  auto settings = loadSettings();
  settings.commandPort = 48801;
  settings.eventPort = 48802;
  settings.webPort = 48800;
  return settings;
}

class RunningDaemon {
 public:
  explicit RunningDaemon(const Settings& settings) : client_(settings), thread_([settings] { runDaemon(settings); }) {
    for (int attempt = 0; attempt < 20 && !client_.isDaemonRunning(); ++attempt) {
    }
  }
  ~RunningDaemon() {
    client_.call("daemon.stop");
    thread_.join();
  }
  const BusClient& client() const { return client_; }

 private:
  BusClient client_;
  std::thread thread_;
};

std::string join(const BusClient& client, const std::string& name) {
  return client.call("agent.join", {{"root", "/repo"}, {"projectName", "repo"}, {"name", name}}).at("agent").at("id");
}

Json hook(const BusClient& client, const std::string& event, const fs::path& directory, const Json& details = Json::object()) {
  Json input{{"hook_event_name", event}, {"session_id", "s1"}, {"cwd", directory.string()}};
  input.update(details);
  return handleHook(client, "claude", input);
}

void projectStaysWhereTheSessionStarted(const BusClient& client, const fs::path& home) {
  const auto start = home / "app", elsewhere = home / "scratch";
  fs::create_directories(start / ".git");
  fs::create_directories(elsewhere);
  const auto projectsBefore = client.call("bus.overview").at("projects").size();
  hook(client, "SessionStart", start);
  hook(client, "PostToolUse", elsewhere);
  hook(client, "SubagentStart", elsewhere, {{"agent_id", "helper"}});
  const auto agent = client.call("agent.standby", {{"key", "claude:s1"}});
  CHECK(agent.at("asleep") == false);
  const auto projects = client.call("bus.overview").at("projects");
  CHECK(projects.size() == projectsBefore + 1);
  const auto app = std::find_if(projects.begin(), projects.end(), [](const auto& project) { return project.at("name") == "app"; });
  CHECK(app->at("online") == 2);
  const auto member = client.call("bus.snapshot", {{"bus", app->at("id")}}).at("agents")[0].at("id");
  const auto job = client.call("job.request", {{"agent", member}, {"root", elsewhere.string()}, {"label", "make"}});
  CHECK(job.at("project") == app->at("id"));
#ifndef _WIN32
  setenv("CLAUDE_PROJECT_DIR", start.c_str(), 1);
  hook(client, "PostToolUse", elsewhere, {{"session_id", "seen-first-in-scratch"}});
  unsetenv("CLAUDE_PROJECT_DIR");
  CHECK(client.call("bus.overview").at("projects").size() == projects.size());
#endif
}

void sleepingAgentIsWokenAndAnswers(const BusClient& client, const fs::path& home) {
  const auto start = home / "app";
  hook(client, "Stop", start);
  const auto asleep = client.call("agent.standby", {{"key", "claude:s1"}});
  CHECK(asleep.at("asleep") == true && asleep.at("messages").empty());
  const auto colleague = client.call("agent.join", {{"root", fs::weakly_canonical(start).generic_string()}, {"projectName", "app"}, {"name", "colleague"}})
                             .at("agent").at("id");
  const auto question = client.call("message.send", {{"agent", colleague}, {"to", asleep.at("agent")}, {"text", "Which port?"}, {"urgency", "wake"}});
  CHECK(question.at("recipients")[0].at("reach") == "waking");
  CHECK(client.call("agent.standby", {{"key", "claude:s1"}}).at("messages").size() == 1);
  const Json wait{{"agent", colleague}, {"peer", asleep.at("agent")}, {"question", question.at("id")}};
  CHECK(client.call("agent.await", wait).at("outcome") == "pending");
  CHECK(client.call("agent.await", {{"agent", asleep.at("agent")}, {"peer", colleague}}).at("outcome") == "mutual_wait");
  client.call("message.send", {{"agent", asleep.at("agent")}, {"text", "8080"}, {"replyTo", question.at("id")}});
  CHECK(client.call("agent.await", wait).at("messages")[0].at("text") == "8080");

  client.call("message.send", {{"agent", colleague}, {"to", asleep.at("agent")}, {"text", "Stop"}, {"urgency", "interrupt"}});
  const Json command{{"tool_name", "Bash"}, {"tool_input", {{"command", "ls"}}}};
  CHECK(hook(client, "PreToolUse", start, command).at("hookSpecificOutput").at("permissionDecision") == "deny");
  CHECK(hook(client, "PreToolUse", start, command).empty());
}

bool rejectsWrongToken(Settings settings) {
  settings.token = "wrong";
  try {
    BusClient(settings).call("bus.overview");
    return false;
  } catch (const DomainError&) {
    return true;
  }
}

}

int main() {
  const auto home = fs::temp_directory_path() / "swarm-bus-tests";
  useTemporaryHome(home);
  const auto settings = testSettings();
  std::string first, second, blockedWork;
  {
    const RunningDaemon daemon(settings);
    const auto& client = daemon.client();
    client.call("machine.configure", {{"cpuPercent", 55}});
    CHECK(loadSettings().limits.cpuPercent == 55);
    CHECK(rejectsWrongToken(settings));
    first = join(client, "first");
    second = join(client, "second");
    client.call("work.announce", {{"agent", first}, {"title", "Login"}, {"paths", {"src/auth"}}});
    const auto change = client.call("work.announce", {{"agent", second}, {"title", "Tokens"}, {"paths", {"src/auth/t.ts"}}});
    blockedWork = change.at("work").at("id");
    CHECK(change.at("work").at("status") == "blocked");
    const auto third = join(client, "third");
    const auto proposal = client.call("proposal.send", {{"agent", third}, {"work", change.at("relations")[0].at("work")}, {"title", "Logout"}, {"paths", {"src/auth/out.ts"}}});
    client.call("proposal.answer", {{"agent", first}, {"proposal", proposal.at("id")}, {"accept", true}});
    CHECK(client.call("work.claim", {{"agent", third}, {"path", "src/auth/out.ts"}}).at("allowed") == true);
    CHECK(client.call("work.claim", {{"agent", first}, {"path", "src/auth/out.ts"}}).at("allowed") == false);
    client.call("message.send", {{"root", "/repo"}, {"projectName", "repo"}, {"text", "Login goes first"}});
    projectStaysWhereTheSessionStarted(client, home);
    sleepingAgentIsWokenAndAnswers(client, home);
  }
  {
    const RunningDaemon daemon(settings);
    const auto& client = daemon.client();
    CHECK(client.call("work.get", {{"work", blockedWork}}).at("status") == "blocked");
    const auto inbox = client.call("message.inbox", {{"agent", second}});
    CHECK(inbox.at("hasUserMessage") == true);
    client.call("agent.leave", {{"agent", first}});
    CHECK(client.call("work.get", {{"work", blockedWork}}).at("status") == "active");
    CHECK(client.call("message.inbox", {{"agent", second}}).at("messages").size() == 1);
  }
  fs::remove_all(home);
}
