#include <filesystem>
#include <thread>

#include "check.hpp"
#include "infrastructure/bus_client.hpp"
#include "infrastructure/daemon.hpp"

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
