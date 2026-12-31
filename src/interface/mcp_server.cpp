#include "interface/mcp_server.hpp"

#include <algorithm>
#include <chrono>
#include <future>
#include <iostream>
#include <list>
#include <thread>

#include "infrastructure/project_locator.hpp"
#include "infrastructure/system.hpp"
#include "interface/agent_guide.hpp"
#include "interface/job_runner.hpp"

namespace swarm {
namespace {

constexpr auto kLatestProtocol = "2025-06-18";
constexpr int kMaxWaitSeconds = 50;
constexpr Millis kMaxSlotHold = 30 * kMinute;
constexpr int kMethodNotFound = -32601;
constexpr int kInvalidParams = -32602;

Json text(const std::string& description) { return {{"type", "string"}, {"description", description}}; }

Json textList(const std::string& description) {
  return {{"type", "array"}, {"items", {{"type", "string"}}}, {"description", description}};
}

Json number(const std::string& description) { return {{"type", "integer"}, {"description", description}}; }

Json choice(const std::vector<std::string>& values) { return {{"type", "string"}, {"enum", values}}; }

Json schemaOf(Json properties, const std::vector<std::string>& required) {
  properties["agent"] = text("Your bus agent id");
  return {{"type", "object"}, {"properties", std::move(properties)}, {"required", required}};
}

Json textResult(const std::string& content, bool isError = false) {
  return {{"content", Json::array({{{"type", "text"}, {"text", content}}})}, {"isError", isError}};
}

Json workScope() {
  return {{"title", text("Short title")},
          {"details", text("What and how, one or two sentences")},
          {"goal", text("Wider goal this serves, e.g. \"checkout redesign\". Agents with the same goal can cooperate")},
          {"paths", textList("Files, folders or globs you will change, relative to the repository root")},
          {"provides", textList("New things others could reuse, e.g. \"date formatting helper\"")},
          {"needs", textList("Things you depend on and would otherwise write yourself")}};
}

class UnknownMethod : public std::runtime_error {
 public:
  explicit UnknownMethod(const std::string& method) : std::runtime_error("Method not found: " + method) {}
};

}

McpServer::McpServer(const BusClient& client, std::istream& input, std::ostream& output)
    : client_(client), input_(input), output_(output) {
  registerSessionTools();
  registerWorkTools();
  registerCooperationTools();
  registerMessageTools();
  registerSlotTools();
}

void McpServer::run() {
  std::thread keeper([this] { keepSlotsAlive(); });
  std::list<std::future<void>> running;
  std::string line;
  while (std::getline(input_, line)) {
    const auto request = Json::parse(line, nullptr, false);
    if (!request.is_object() || !request.contains("id") || !request.contains("method")) continue;
    running.remove_if([](const auto& task) { return task.wait_for(std::chrono::seconds(0)) == std::future_status::ready; });
    running.push_back(std::async(std::launch::async, [this, request] { dispatch(request); }));
  }
  closing_ = true;
  running.clear();
  keeper.join();
  leaveAll();
}

void McpServer::dispatch(const Json& request) {
  Json response{{"jsonrpc", "2.0"}, {"id", request.at("id")}};
  try {
    response["result"] = respondTo(request.at("method"), request.value("params", Json::object()));
  } catch (const UnknownMethod& error) {
    response["error"] = {{"code", kMethodNotFound}, {"message", error.what()}};
  } catch (const std::exception& error) {
    response["error"] = {{"code", kInvalidParams}, {"message", error.what()}};
  }
  send(response);
}

Json McpServer::respondTo(const std::string& method, const Json& params) {
  if (method == "initialize")
    return {{"protocolVersion", params.value("protocolVersion", kLatestProtocol)},
            {"capabilities", {{"tools", Json::object()}}},
            {"serverInfo", {{"name", "swarm-bus"}, {"version", SWARM_BUS_VERSION}}},
            {"instructions", agentGuide() + "If you were not told your bus agent id, call bus_join first."}};
  if (method == "ping") return Json::object();
  if (method == "tools/call") return callTool(params);
  if (method != "tools/list") throw UnknownMethod(method);
  Json tools = Json::array();
  for (const auto& [name, tool] : tools_)
    tools.push_back({{"name", name}, {"description", tool.description}, {"inputSchema", tool.schema}});
  return {{"tools", tools}};
}

Json McpServer::callTool(const Json& params) {
  const auto tool = tools_.find(params.value("name", ""));
  if (tool == tools_.end()) throw DomainError("Unknown tool");
  try {
    client_.ensureDaemon();
    return textResult(tool->second.execute(params.value("arguments", Json::object())));
  } catch (const std::exception& error) {
    return textResult(error.what(), true);
  }
}

void McpServer::send(const Json& message) {
  const std::lock_guard lock(outputMutex_);
  output_ << toText(message) << "\n" << std::flush;
}

void McpServer::registerSessionTools() {
  tools_["bus_join"] = {"Join the project bus. Returns your agent id, who is online, open work and user guidance. "
                        "Subagents must join separately under their own name.",
                        schemaOf({{"name", text("Short name describing your role")},
                                  {"provider", text("claude, codex, gemini, opencode, cursor, ...")},
                                  {"task", text("What you are working on, one sentence")},
                                  {"directory", text("Folder your session was started in. Only needed when this server runs elsewhere")}},
                                 {"name", "task"}),
                        [this](const Json& arguments) { return join(arguments); }};
  tools_["bus_status"] = {
      "Show who works, waits or sleeps, open work and user guidance of the project. Scope global lists the agents of all "
      "projects on this computer.",
      schemaOf({{"scope", choice({"project", "global"})}}, {}), [this](const Json& arguments) {
        const auto agent = agentOf(arguments);
        if (arguments.value("scope", "project") == kGlobalBus)
          return describeDirectory(client_.call("agent.directory")) + unreadFor(agent);
        return describeBriefing(client_.call("agent.brief", {{"agent", agent}})) + unreadFor(agent);
      }};
}

void McpServer::registerWorkTools() {
  auto announced = workScope();
  announced["planned"] = {{"type", "boolean"}, {"description", "true when you will do it later"}};
  tools_["bus_announce"] = {
      "Announce work before changing code. Claims the paths and reports conflicts, duplicates and dependencies. A "
      "BLOCKED answer means you must wait.",
      schemaOf(announced, {"title", "paths"}), [this](const Json& arguments) { return execute("work.announce", arguments, describeChange); }};

  auto updated = workScope();
  updated["work"] = text("Work id");
  updated["status"] = choice({"planned", "active", "done", "abandoned"});
  updated["result"] = text("When done: what exists now and where, so others can reuse it");
  tools_["bus_update"] = {"Update, finish or abandon announced work. Finishing releases its paths and unblocks others.",
                          schemaOf(updated, {"work"}), [this](const Json& arguments) { return execute("work.update", arguments, describeChange); }};
}

void McpServer::registerCooperationTools() {
  tools_["bus_propose"] = {
      "Propose to the owner of a work to split it. If they accept, you become a team and the listed paths move to you.",
      schemaOf({{"work", text("Work id of the other agent")},
                {"title", text("Part you would do, a few words")},
                {"text", text("Interfaces or details to agree on, optional")},
                {"paths", textList("Paths you want to take over")},
                {"myWork", text("Your own work id this belongs to, if you announced one")}},
               {"work", "title"}),
      [this](const Json& arguments) {
        return execute("proposal.send", arguments, [](const Json& proposal) {
          return "Proposal " + proposal.value("id", "") + " sent. The answer arrives as a message, bus_wait waits for it.\n";
        });
      }};
  tools_["bus_answer"] = {"Accept or decline a proposal to split your work.",
                          schemaOf({{"proposal", text("Proposal id")},
                                    {"accept", {{"type", "boolean"}}},
                                    {"text", text("Agreement details such as interfaces, or why not")},
                                    {"paths", textList("Paths you hand over, if they differ from the requested ones")}},
                                   {"proposal", "accept"}),
                          [this](const Json& arguments) {
                            return execute("proposal.answer", arguments, [](const Json& proposal) {
                              return "Proposal " + proposal.value("id", "") + " is " + proposal.value("status", "") +
                                     ". Do not edit paths you handed over.\n";
                            });
                          }};
  auto offered = workScope();
  offered["work"] = text("Your own unfinished work id to hand off. Leave empty for a new task");
  offered["to"] = text("Agent id that should continue your work, optional");
  tools_["bus_offer"] = {
      "Post an open task any agent may take, or hand off your unfinished work. Put everything the next agent must know "
      "into details.",
      schemaOf(offered, {}), [this](const Json& arguments) {
        return execute("task.offer", arguments, [](const Json& work) { return "Offered: " + describeWork(work) + "\n"; });
      }};
  tools_["bus_take"] = {"Take an open task. It becomes your work with its paths claimed.",
                        schemaOf({{"work", text("Work id of the open task")}}, {"work"}), [this](const Json& arguments) {
                          return execute("task.take", arguments, [](const Json& change) {
                            return describeChange(change) + describeWork(change.at("work")) + "\n" +
                                   change.at("work").value("details", "") + "\n";
                          });
                        }};
  tools_["bus_note"] = {"Record a decision or fact all agents of the project must know. The same topic is overwritten.",
                        schemaOf({{"topic", text("Short topic, e.g. \"error format\"")},
                                  {"text", text("The decision, under 600 characters")}},
                                 {"topic", "text"}),
                        [this](const Json& arguments) {
                          return execute("note.write", arguments, [](const Json&) { return "Noted.\n"; });
                        }};
}

void McpServer::registerMessageTools() {
  const auto urgency = Json{{"type", "string"},
                            {"enum", {"normal", "wake", "interrupt"}},
                            {"description",
                             "normal: read between steps or when awake. wake: also wakes a sleeping agent. interrupt: also "
                             "stops the next action of a working agent until it has read this, only when it is about to "
                             "do harm or wasted work"}};
  tools_["bus_send"] = {"Send a short message to agents or answer one. Tells you when each recipient will read it.",
                        schemaOf({{"text", text("Message")},
                                  {"to", text("Agent id, several ids separated by commas, `team` for your teammates, or "
                                              "`user`. Empty means the sender when you answer, else everyone in scope")},
                                  {"scope", choice({"project", "global"})},
                                  {"urgency", urgency},
                                  {"replyTo", number("Message number you answer. Wakes the one who asked")}},
                                 {"text"}),
                        [this](const Json& arguments) {
                          auto params = arguments;
                          if (arguments.value("scope", "project") == kGlobalBus) params["bus"] = kGlobalBus;
                          return execute("message.send", params, describeReceipt);
                        }};
  tools_["bus_ask"] = {
      "Ask another agent a question and wait for the answer. Wakes the agent if it sleeps.",
      schemaOf({{"to", text("Agent id")},
                {"question", text("The question, with everything needed to answer it")},
                {"urgency", urgency},
                {"seconds", number("How long to wait, at most 50, default 45")}},
               {"to", "question"}),
      [this](const Json& arguments) { return ask(arguments); }};
  tools_["bus_inbox"] = {"Read new messages from the user, the bus and other agents.", schemaOf(Json::object(), {}),
                         [this](const Json& arguments) {
                           const auto unread = unreadFor(agentOf(arguments));
                           return unread.empty() ? "No new messages." : unread;
                         }};
  tools_["bus_wait"] = {
      "Wait until your blocked work may start or another agent's work is finished (pass work), another agent has nothing "
      "to do (pass peer), or a new message arrives. For long waits use bus_follow_up.",
      schemaOf({{"work", text("Work id to wait for")},
                {"peer", text("Agent id to wait for")},
                {"seconds", number("At most 50, default 45")}},
               {}),
      [this](const Json& arguments) { return waitForNews(arguments); }};
  tools_["bus_follow_up"] = {
      "Ask the bus to message you when a work ends, another agent has nothing to do, or some minutes have passed, "
      "whichever comes first. You can go on or end your turn: the message wakes you.",
      schemaOf({{"work", text("Work id")},
                {"peer", text("Agent id")},
                {"minutes", number("1 to 1440")},
                {"text", text("Note to yourself: what to do then")}},
               {}),
      [this](const Json& arguments) {
        return execute("followup.schedule", arguments, [](const Json&) { return "The bus will tell you.\n"; });
      }};
}

void McpServer::registerSlotTools() {
  tools_["bus_slot_acquire"] = {
      "Reserve a machine slot for a heavy command when `swarm-bus run` cannot be used. Release it right after.",
      schemaOf({{"command", text("Command you will run")}, {"kind", choice({"test", "build", "deploy", "other"})}},
               {"command", "kind"}),
      [this](const Json& arguments) { return acquireSlot(arguments); }};
  tools_["bus_slot_release"] = {"Release a machine slot.",
                                schemaOf({{"job", text("Job id")}, {"exitCode", number("Exit code of the command")}},
                                         {"job"}),
                                [this](const Json& arguments) { return releaseSlot(arguments); }};
}

std::string McpServer::execute(const std::string& method, const Json& arguments,
                               const std::function<std::string(const Json&)>& describe) {
  auto params = arguments;
  const auto agent = agentOf(arguments);
  params["agent"] = agent;
  return describe(client_.call(method, params)) + unreadFor(agent);
}

std::string McpServer::agentOf(const Json& arguments) {
  const auto given = arguments.value("agent", "");
  if (!given.empty()) return given;
  const std::lock_guard lock(sessionMutex_);
  if (ownAgents_.size() == 1) return *ownAgents_.begin();
  throw DomainError("Pass `agent`: the bus agent id you were given. If you have none, call bus_join first.");
}

std::string McpServer::unreadFor(const std::string& agent) {
  const auto inbox = client_.call("message.inbox", {{"agent", agent}});
  return inbox.at("messages").empty() ? "" : "New messages:\n" + describeMessages(inbox.at("messages"));
}

std::string McpServer::join(const Json& arguments) {
  const auto directory = arguments.value("directory", "");
  const auto location = locateSession(directory.empty() ? std::filesystem::current_path() : std::filesystem::path(directory));
  const auto known = arguments.value("agent", "");
  const auto briefing = client_.call("agent.join", {{"agent", known},
                                                    {"root", location.root},
                                                    {"projectName", location.name},
                                                    {"name", arguments.value("name", "")},
                                                    {"provider", arguments.value("provider", "")},
                                                    {"task", arguments.value("task", "")},
                                                    {"worktree", location.worktree},
                                                    {"branch", location.branch}});
  const auto id = briefing.at("agent").at("id").get<std::string>();
  if (known != id) {
    const std::lock_guard lock(sessionMutex_);
    ownAgents_.insert(id);
  }
  return describeBriefing(briefing);
}

std::string McpServer::waitForNews(const Json& arguments) {
  return waitUntilSettled({{"agent", agentOf(arguments)},
                           {"work", arguments.value("work", "")},
                           {"peer", arguments.value("peer", "")}},
                          arguments);
}

std::string McpServer::ask(const Json& arguments) {
  const auto agent = agentOf(arguments);
  const auto peer = arguments.at("to").get<std::string>();
  const auto sent = client_.call("message.send", {{"agent", agent},
                                                  {"to", peer},
                                                  {"text", arguments.at("question")},
                                                  {"urgency", arguments.value("urgency", Urgency::Wake)},
                                                  {"expectsReply", true}});
  const auto receipt = describeReceipt(sent);
  if (!willBeReadSoon(sent)) return receipt + "Do not wait for the answer. It arrives as a message.\n" + unreadFor(agent);
  return receipt + waitUntilSettled({{"agent", agent}, {"peer", peer}, {"question", sent.at("id")}}, arguments);
}

std::string McpServer::waitUntilSettled(const Json& wait, const Json& arguments) {
  const auto seconds = std::clamp(arguments.value("seconds", 45), 1, kMaxWaitSeconds);
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(seconds);
  BusEvents events(client_);
  while (!closing_) {
    const auto report = client_.call("agent.await", wait);
    const auto outcome = report.at("outcome").get<WaitOutcome>();
    const bool isFinished = outcome == WaitOutcome::WorkMayStart || outcome == WaitOutcome::WorkFinished;
    if (isFinished) return describeFinishedWait(client_.call("work.get", {{"work", wait.at("work")}}), outcome);
    if (outcome != WaitOutcome::Pending) return describeWait(report);
    if (std::chrono::steady_clock::now() >= deadline) break;
    events.waitForChange(kSecond);
  }
  return describeUnfinishedWait();
}

std::string McpServer::acquireSlot(const Json& arguments) {
  const auto agent = agentOf(arguments);
  const auto job = client_.call("job.request", jobRequest({.kind = arguments.value("kind", JobKind::Other),
                                                           .agent = agent,
                                                           .command = {arguments.at("command").get<std::string>()}}));
  const auto id = job.at("id").get<std::string>();
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(kMaxWaitSeconds);
  BusEvents events(client_);
  while (!closing_ && std::chrono::steady_clock::now() < deadline) {
    const auto status = client_.call("job.heartbeat", {{"job", id}}).at("status").get<JobStatus>();
    if (status == JobStatus::Cancelled) return "The user cancelled this command. Do not run it.";
    if (status == JobStatus::Running) {
      const std::lock_guard lock(sessionMutex_);
      heldSlots_[id] = SystemClock().now();
      return "Slot granted: " + id + ". Run the command now, then call bus_slot_release.";
    }
    events.waitForChange(kSecond);
  }
  client_.call("job.cancel", {{"job", id}});
  return "Machine is busy, no free slot yet. Do something else or call bus_slot_acquire again.";
}

std::string McpServer::releaseSlot(const Json& arguments) {
  const auto id = arguments.at("job").get<std::string>();
  {
    const std::lock_guard lock(sessionMutex_);
    heldSlots_.erase(id);
  }
  client_.call("job.finish", {{"job", id}, {"exitCode", arguments.value("exitCode", 0)}});
  return "Released " + id + ".";
}

void McpServer::keepSlotsAlive() {
  constexpr int ticksPerHeartbeat = 40;
  for (int tick = 0; !closing_; tick = (tick + 1) % ticksPerHeartbeat) {
    std::this_thread::sleep_for(std::chrono::milliseconds(250));
    if (tick != 0) continue;
    Strings held;
    {
      const std::lock_guard lock(sessionMutex_);
      std::erase_if(heldSlots_, [](const auto& slot) { return SystemClock().now() - slot.second > kMaxSlotHold; });
      for (const auto& [id, since] : heldSlots_) held.push_back(id);
    }
    for (const auto& id : held) {
      try {
        client_.call("job.heartbeat", {{"job", id}});
      } catch (const std::exception& error) {
        std::cerr << "swarm-bus: " << error.what() << "\n";
      }
    }
  }
}

void McpServer::leaveAll() {
  for (const auto& agent : ownAgents_) {
    try {
      client_.call("agent.leave", {{"agent", agent}}, kSecond);
    } catch (const std::exception&) {
      return;
    }
  }
}

}
