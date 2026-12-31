#include <algorithm>
#include <functional>
#include <iostream>
#include <iterator>
#include <map>

#include "infrastructure/bus_client.hpp"
#include "infrastructure/daemon.hpp"
#include "infrastructure/project_locator.hpp"
#include "infrastructure/system.hpp"
#include "infrastructure/web_server.hpp"
#include "interface/agent_guide.hpp"
#include "interface/autostart.hpp"
#include "interface/hook_handler.hpp"
#include "interface/job_runner.hpp"
#include "interface/mcp_server.hpp"
#include "interface/provider_setup.hpp"
#include "interface/standby.hpp"

namespace swarm {
namespace {

using Arguments = std::vector<std::string>;

constexpr auto kUsage = R"(swarm-bus - lets coding agents on this computer coordinate

  swarm-bus setup [provider] [--no-autostart]   connect claude, codex, gemini, opencode, cursor
  swarm-bus uninstall [provider]                disconnect them
  swarm-bus ui                                  print web UI addresses
  swarm-bus status                              show projects, agents and the job queue
  swarm-bus send [--global] [--to agent] [--wake | --interrupt] text
                                                send a message to agents
  swarm-bus run [--kind test|build|deploy|other] [--agent id] [--weight n] [--key name] -- command
                                                run a command when a machine slot is free
  swarm-bus config lan on|off                   open the web UI for phones in the local network
  swarm-bus config slots <n>                    heavy commands allowed at the same time
  swarm-bus config load on|off                  hold new heavy commands while the computer is loaded
  swarm-bus config cpu|memory <percent>         load limits used when that is on, 100 means no limit
  swarm-bus config guard on|off                 make agents use the queue for heavy commands
  swarm-bus start | stop | serve                control the daemon
  swarm-bus mcp | hook <provider>               used by agents
)";

constexpr auto kStandby = "standby";

class UsageError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

bool takeFlag(Arguments& arguments, const std::string& flag) { return std::erase(arguments, flag) > 0; }

std::string takeOption(Arguments& arguments, const std::string& option) {
  const auto found = std::find(arguments.begin(), arguments.end(), option);
  if (found == arguments.end()) return {};
  if (std::next(found) == arguments.end()) throw UsageError("Missing value for " + option);
  const auto value = *std::next(found);
  arguments.erase(found, found + 2);
  return value;
}

std::string joined(const Arguments& arguments) {
  std::string text;
  for (const auto& argument : arguments) text += (text.empty() ? "" : " ") + argument;
  return text;
}

std::string webAddress(const Settings& settings, const std::string& host) {
  return "http://" + host + ":" + std::to_string(settings.webPort) + "/#token=" + settings.token;
}

void stopDaemon(const BusClient& client) {
  constexpr int attempts = 30;
  if (!client.isDaemonRunning()) return;
  client.call("daemon.stop");
  for (int attempt = 0; attempt < attempts && client.isDaemonRunning(); ++attempt) {
  }
}

int serve(const Arguments&) {
  const auto settings = loadSettings();
  if (BusClient(settings).isDaemonRunning()) {
    std::cerr << "swarm-bus is already running\n";
    return 0;
  }
  runDaemon(settings);
  return 0;
}

int start(const Arguments&) {
  BusClient(loadSettings()).ensureDaemon();
  std::cout << "swarm-bus is running\n";
  return 0;
}

int stop(const Arguments&) {
  stopDaemon(BusClient(loadSettings()));
  std::cout << "swarm-bus is stopped\n";
  return 0;
}

int showUi(const Arguments&) {
  const auto settings = loadSettings();
  BusClient(settings).ensureDaemon();
  std::cout << "This computer (browser or T3 Code preview tab):\n  " << webAddress(settings, "127.0.0.1") << "\n";
  if (settings.lan) std::cout << "Phone in the same network:\n  " << webAddress(settings, lanAddress()) << "\n";
  else std::cout << "For phones run: swarm-bus config lan on\n";
  std::cout << "The link contains your access token. Do not share it.\n";
  return 0;
}

std::string describeLoad(const MachineLoad& load, const MachineLimits& limits) {
  const auto describe = [&](const std::string& name, int percent, int limit) {
    const auto text = name + " " + std::to_string(percent) + "%";
    return limits.holdOnLoad ? text + " (limit " + std::to_string(limit) + "%)" : text;
  };
  return describe("CPU", load.cpuPercent, limits.cpuPercent) + ", " +
         describe("memory", load.memoryPercent, limits.memoryPercent) + (limits.holdOnLoad ? "" : ", load limits off");
}

int showStatus(const Arguments&) {
  const BusClient client(loadSettings());
  if (!client.isDaemonRunning()) {
    std::cout << "swarm-bus is not running\n";
    return 1;
  }
  const auto overview = client.call("bus.overview");
  const auto& machine = overview.at("machine");
  std::cout << "Machine slots: " << machine.at("used") << "/" << machine.at("limits").at("slots") << " used, "
            << machine.at("queued") << " queued\n"
            << describeLoad(machine.at("load").get<MachineLoad>(), machine.at("limits").get<MachineLimits>()) << "\n";
  for (const auto& project : overview.at("projects")) {
    std::cout << "\n" << project.value("name", "") << "  " << project.value("root", "") << "\n";
    const auto snapshot = client.call("bus.snapshot", {{"bus", project.at("id")}});
    for (const auto& agent : snapshot.at("agents"))
      if (agent.value("online", false)) std::cout << "  agent " << agent.value("id", "") << ", " << describePresence(agent) << "\n";
    for (const auto& work : snapshot.at("works"))
      if (work.get<Work>().isOpen()) std::cout << "  work  " << describeWork(work) << "\n";
  }
  return 0;
}

int sendMessage(const Arguments& given) {
  auto arguments = given;
  const bool global = takeFlag(arguments, "--global");
  const bool wakes = takeFlag(arguments, "--wake");
  const bool interrupts = takeFlag(arguments, "--interrupt");
  const auto recipient = takeOption(arguments, "--to");
  if (arguments.empty()) throw UsageError("Message text is missing");
  Json params{{"text", joined(arguments)}, {"to", recipient}};
  if (wakes) params["urgency"] = Urgency::Wake;
  if (interrupts) params["urgency"] = Urgency::Interrupt;
  if (global) params["bus"] = kGlobalBus;
  if (!global && recipient.empty()) {
    const auto location = locateSession(std::filesystem::current_path());
    params["root"] = location.root;
    params["projectName"] = location.name;
  }
  const BusClient client(loadSettings());
  client.ensureDaemon();
  std::cout << describeReceipt(client.call("message.send", params));
  return 0;
}

int runJob(const Arguments& given) {
  const auto separator = std::find(given.begin(), given.end(), "--");
  if (separator == given.end() || std::next(separator) == given.end()) throw UsageError("Usage: swarm-bus run [options] -- command");
  Arguments options(given.begin(), separator);
  RunOptions run;
  run.command.assign(std::next(separator), given.end());
  if (const auto kind = takeOption(options, "--kind"); !kind.empty()) run.kind = Json(kind).get<JobKind>();
  if (const auto weight = takeOption(options, "--weight"); !weight.empty()) run.weight = std::stoi(weight);
  run.agent = takeOption(options, "--agent");
  run.label = takeOption(options, "--label");
  run.exclusiveKey = takeOption(options, "--key");
  if (!options.empty()) throw UsageError("Unknown option: " + options.front());
  return runAsJob(BusClient(loadSettings()), run);
}

int runHook(const Arguments& arguments) {
  try {
    const auto input = Json::parse(std::cin);
    const auto provider = arguments.empty() ? "claude" : arguments.front();
    const BusClient client(loadSettings());
    if (arguments.size() > 1 && arguments[1] == kStandby) return standByWhileAsleep(client, provider, input);
    const auto response = handleHook(client, provider, input);
    if (!response.empty()) std::cout << toText(response) << "\n";
  } catch (const std::exception& error) {
    std::cerr << "swarm-bus: " << error.what() << "\n";
  }
  return 0;
}

int serveMcp(const Arguments&) {
  McpServer(BusClient(loadSettings()), std::cin, std::cout).run();
  return 0;
}

int print(const std::vector<SetupReport>& reports) {
  bool failed = false;
  for (const auto& report : reports) {
    std::cout << "  " << report.provider << ": " << report.outcome << "\n";
    failed = failed || report.outcome.starts_with("failed");
  }
  return failed ? 1 : 0;
}

int setup(const Arguments& given) {
  auto arguments = given;
  const bool autostart = !takeFlag(arguments, "--no-autostart");
  const int result = print(connectProviders(arguments.empty() ? "" : arguments.front()));
  if (autostart) enableAutostart();
  std::cout << "Restart running agent sessions to connect them.\n\n";
  showUi({});
  return result;
}

int uninstall(const Arguments& arguments) {
  const int result = print(disconnectProviders(arguments.empty() ? "" : arguments.front()));
  if (!arguments.empty()) return result;
  disableAutostart();
  stopDaemon(BusClient(loadSettings()));
  std::cout << "State is kept in " << stateHome().string() << "\n";
  return result;
}

bool parseSwitch(const std::string& value) {
  if (value != "on" && value != "off") throw UsageError("Expected on or off");
  return value == "on";
}

int configureLimit(const std::string& limit, const Json& value) {
  const BusClient client(loadSettings());
  client.ensureDaemon();
  client.call("machine.configure", {{limit, value}});
  return 0;
}

int configure(const Arguments& arguments) {
  if (arguments.size() != 2) throw UsageError("Usage: swarm-bus config lan|slots|load|cpu|memory|guard <value>");
  const auto& name = arguments[0];
  const auto& value = arguments[1];
  if (name == "slots") return configureLimit("slots", std::stoi(value));
  if (name == "cpu") return configureLimit("cpuPercent", std::stoi(value));
  if (name == "memory") return configureLimit("memoryPercent", std::stoi(value));
  if (name == "load") return configureLimit("holdOnLoad", parseSwitch(value));
  auto settings = loadSettings();
  if (name == "lan") settings.lan = parseSwitch(value);
  else if (name == "guard") settings.guardJobs = parseSwitch(value);
  else throw UsageError("Unknown setting: " + name);
  saveSettings(settings);
  if (name != "lan") return 0;
  stopDaemon(BusClient(settings));
  return showUi({});
}

int showVersion(const Arguments&) {
  std::cout << SWARM_BUS_VERSION << "\n";
  return 0;
}

int execute(const Arguments& given) {
  const std::map<std::string, std::function<int(const Arguments&)>> commands{
      {"serve", serve},     {"start", start},       {"stop", stop},           {"ui", showUi},
      {"status", showStatus}, {"send", sendMessage}, {"run", runJob},          {"hook", runHook},
      {"mcp", serveMcp},    {"setup", setup},       {"uninstall", uninstall}, {"config", configure},
      {"version", showVersion}, {"--version", showVersion}};
  const auto command = given.empty() ? commands.end() : commands.find(given.front());
  if (command == commands.end()) throw UsageError(kUsage);
  return command->second(Arguments(given.begin() + 1, given.end()));
}

}
}

int main(int argc, char** argv) {
  try {
    return swarm::execute({argv + 1, argv + argc});
  } catch (const std::exception& error) {
    std::cerr << error.what() << "\n";
    return 2;
  }
}
