#include "interface/hook_handler.hpp"

#include <algorithm>
#include <filesystem>
#include <functional>
#include <map>
#include <set>
#include <sstream>

#include "infrastructure/project_locator.hpp"
#include "infrastructure/system.hpp"
#include "interface/agent_guide.hpp"

namespace swarm {
namespace {

enum class Moment { SessionStart, SubagentStart, Prompt, BeforeTool, AfterTool, Stop, SubagentStop, SessionEnd };

const std::map<std::string, Moment> kMoments{{"SessionStart", Moment::SessionStart},
                                             {"SubagentStart", Moment::SubagentStart},
                                             {"UserPromptSubmit", Moment::Prompt},
                                             {"BeforeAgent", Moment::Prompt},
                                             {"PreToolUse", Moment::BeforeTool},
                                             {"BeforeTool", Moment::BeforeTool},
                                             {"PostToolUse", Moment::AfterTool},
                                             {"AfterTool", Moment::AfterTool},
                                             {"Stop", Moment::Stop},
                                             {"AfterAgent", Moment::Stop},
                                             {"SubagentStop", Moment::SubagentStop},
                                             {"SessionEnd", Moment::SessionEnd}};

const std::set<std::string> kShellTools{"Bash", "run_shell_command", "shell"};
const std::set<std::string> kEditTools{"Edit", "Write", "MultiEdit", "NotebookEdit", "write_file", "replace"};
constexpr auto kPatchTool = "apply_patch";
constexpr auto kPromptByHarness = "<task-notification>";

bool isBusTool(const std::string& tool) {
  return tool.starts_with("mcp") && tool.find("swarm") != std::string::npos && tool.find("bus_") != std::string::npos;
}

Strings pathsInPatch(const std::string& patch) {
  Strings paths;
  std::istringstream lines(patch);
  std::string line;
  while (std::getline(lines, line))
    for (const std::string marker : {"*** Add File: ", "*** Update File: ", "*** Delete File: ", "*** Move to: "})
      if (line.starts_with(marker)) paths.push_back(line.substr(marker.size()));
  return paths;
}

Strings editedPaths(const std::string& tool, const Json& arguments) {
  if (tool == kPatchTool) return pathsInPatch(arguments.value("command", arguments.value("input", "")));
  if (!kEditTools.contains(tool)) return {};
  const auto path = arguments.value("file_path", arguments.value("notebook_path", ""));
  return path.empty() ? Strings{} : Strings{path};
}

std::string sessionKey(const std::string& provider, const Json& input) {
  return provider + ":" + input.value("session_id", "");
}

class HookSession {
 public:
  HookSession(const BusClient& client, const std::string& provider, const Json& input)
      : client_(client),
        provider_(provider),
        input_(input),
        event_(input.value("hook_event_name", "")),
        directory_(input.value("cwd", std::filesystem::current_path().string())) {}

  Json respond() {
    const auto moment = kMoments.find(event_);
    if (moment == kMoments.end()) return Json::object();
    const bool starts = moment->second == Moment::SessionStart || moment->second == Moment::SubagentStart;
    if (starts) client_.ensureDaemon();
    briefing_ = join();
    agent_ = briefing_.at("agent").at("id");
    switch (moment->second) {
      case Moment::SessionStart:
      case Moment::SubagentStart: return context(agentGuide() + describeBriefing(briefing_));
      case Moment::Prompt: return onPrompt();
      case Moment::AfterTool: return context(unread());
      case Moment::BeforeTool: return checkTool();
      case Moment::Stop: return onStop();
      case Moment::SubagentStop: return onSubagentStop();
      case Moment::SessionEnd: return leave();
    }
    return Json::object();
  }

 private:
  Json join() const {
    const auto location = locateSession(directory_);
    const auto subagent = input_.value("agent_id", "");
    return client_.call("agent.join",
                        {{"key", agentKey(provider_, input_)},
                         {"parentKey", subagent.empty() ? "" : sessionKey(provider_, input_)},
                         {"root", location.root},
                         {"projectName", location.name},
                         {"name", subagent.empty() ? provider_ : input_.value("agent_type", provider_ + " subagent")},
                         {"provider", provider_},
                         {"worktree", location.worktree},
                         {"branch", location.branch}},
                        kSecond);
  }

  Json context(const std::string& text) const {
    if (text.empty()) return Json::object();
    return {{"hookSpecificOutput", {{"hookEventName", event_}, {"additionalContext", text}}}};
  }

  Json deny(const std::string& reason) const {
    if (provider_ == "gemini") return {{"decision", "deny"}, {"reason", reason}};
    return {{"hookSpecificOutput",
             {{"hookEventName", event_}, {"permissionDecision", "deny"}, {"permissionDecisionReason", reason}}}};
  }

  static Json keepGoing(const std::string& reason) { return {{"decision", "block"}, {"reason", reason}}; }

  std::string unread() const {
    const auto messages = client_.call("message.inbox", {{"agent", agent_}}).at("messages");
    return messages.empty() ? "" : "New swarm-bus messages:\n" + describeMessages(messages);
  }

  Json checkTool() const {
    const auto tool = input_.value("tool_name", "");
    const auto arguments = input_.value("tool_input", Json::object());
    if (isBusTool(tool)) return checkIdentity(arguments);
    if (hasUnread([](const auto& message) { return message.at("urgency") == Urgency::Interrupt; }))
      return deny("swarm-bus: this call was not executed because you were interrupted. Read this first, then repeat the "
                  "call if it is still right.\n" + unread());
    if (kShellTools.contains(tool)) return checkCommand(arguments.value("command", ""));
    for (const auto& path : editedPaths(tool, arguments)) {
      const auto response = checkEdit(path);
      if (!response.empty()) return response;
    }
    return Json::object();
  }

  Json checkIdentity(const Json& arguments) const {
    if (arguments.value("agent", "") == agent_) return Json::object();
    return deny("swarm-bus: you are already connected and your own bus agent id is " + agent_ +
                ". Repeat the call with agent \"" + agent_ + "\".");
  }

  Json checkCommand(const std::string& command) const {
    if (!client_.settings().guardJobs || command.find("swarm-bus") != std::string::npos) return Json::object();
    const auto kind = classifyHeavyCommand(command);
    if (!kind) return Json::object();
    return deny("swarm-bus: heavy commands go through the machine queue so that agents do not overload the computer. "
                "Run this instead, with a long timeout or in background:\n" +
                runCommand() + " --kind " + Json(*kind).get<std::string>() + " --agent " + agent_ + " -- " +
                posixQuoted(command));
  }

  Json checkEdit(const std::string& path) const {
    const auto file = std::filesystem::path(directory_) / path;
    const auto location = locateProject(file.parent_path());
    if (location.root != briefing_.at("project").value("root", "")) return Json::object();
    const auto relative = relativeToWorktree(location, file);
    if (relative.empty()) return Json::object();
    const auto claim = client_.call("work.claim", {{"agent", agent_}, {"path", relative}}, kSecond);
    return claim.value("allowed", true) ? Json::object() : deny(describeHolder(claim, relative));
  }

  bool isContinuation() const { return input_.value("stop_hook_active", false); }

  bool hasUnread(const std::function<bool(const Json&)>& matches) const {
    const auto messages = client_.call("message.inbox", {{"agent", agent_}, {"peek", true}}).at("messages");
    return std::any_of(messages.begin(), messages.end(), matches);
  }

  bool hasReasonToStay() const {
    return hasUnread([](const auto& message) {
      return message.at("kind") != MessageKind::Agent || message.at("urgency") != Urgency::Normal;
    });
  }

  Json onPrompt() const {
    const bool byUser = !input_.value("prompt", "").starts_with(kPromptByHarness);
    if (byUser) client_.call("agent.prompted", {{"agent", agent_}});
    return context(unread());
  }

  Json onStop() const {
    if (!isContinuation() && hasReasonToStay()) return keepGoing(unread());
    client_.call("agent.sleep", {{"agent", agent_}});
    return Json::object();
  }

  Json onSubagentStop() const {
    client_.call("agent.pause", {{"agent", agent_}});
    if (!isContinuation()) {
      if (hasReasonToStay()) return keepGoing(unread());
      if (const auto open = openWorks(); !open.empty())
        return keepGoing("swarm-bus: close your work with bus_update (done with a result, or abandoned) before you stop:\n" + open);
    }
    return leave();
  }

  std::string openWorks() const {
    std::string text;
    for (const auto& work : join().at("works"))
      if (work.at("agent") == agent_) text += "- " + describeWork(work) + "\n";
    return text;
  }

  Json leave() const {
    client_.call("agent.leave", {{"agent", agent_}});
    return Json::object();
  }

  const BusClient& client_;
  std::string provider_;
  const Json& input_;
  std::string event_;
  std::string directory_;
  Json briefing_;
  std::string agent_;
};

}

std::string agentKey(const std::string& provider, const Json& input) {
  const auto subagent = input.value("agent_id", "");
  return sessionKey(provider, input) + (subagent.empty() ? "" : ":" + subagent);
}

Json handleHook(const BusClient& client, const std::string& provider, const Json& input) {
  return HookSession(client, provider, input).respond();
}

}
