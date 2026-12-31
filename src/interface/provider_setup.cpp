#include "interface/provider_setup.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>

#include "infrastructure/settings.hpp"
#include "infrastructure/serialization.hpp"
#include "infrastructure/system.hpp"
#include "interface/agent_guide.hpp"

namespace swarm {
namespace {

namespace fs = std::filesystem;
using OrderedJson = nlohmann::ordered_json;

constexpr auto kName = "swarm-bus";
constexpr auto kBlockStart = "# >>> swarm-bus >>>";
constexpr auto kBlockEnd = "# <<< swarm-bus <<<";
constexpr auto kHookMarker = " hook ";

struct HookEvent {
  std::string name;
  std::string matcher;
};

struct Provider {
  std::string name;
  fs::path home;
  std::function<void()> connect;
  std::function<void()> disconnect;
};

fs::path configHome(const char* variable, const fs::path& fallback) {
  const char* value = std::getenv(variable);
  return value && *value ? fs::path(value) : userHome() / fallback;
}

std::string programPath() { return executablePath().generic_string(); }

std::string readText(const fs::path& file) {
  std::ifstream stream(file, std::ios::binary);
  return {std::istreambuf_iterator<char>(stream), {}};
}

void writeText(const fs::path& file, const std::string& content) {
  if (content == readText(file)) return;
  fs::create_directories(file.parent_path());
  if (fs::exists(file)) fs::copy_file(file, file.string() + ".swarm-bus.bak", fs::copy_options::skip_existing);
  std::ofstream stream(file, std::ios::binary);
  stream << content;
  if (!stream) throw std::runtime_error("cannot write " + file.string());
}

void editJson(const fs::path& file, const std::function<void(OrderedJson&)>& edit) {
  const auto content = readText(file);
  auto document = content.empty() ? OrderedJson::object() : OrderedJson::parse(content, nullptr, false);
  if (!document.is_object()) throw std::runtime_error(file.string() + " is not plain JSON, edit it by hand (see README)");
  const auto before = document;
  edit(document);
  if (document != before) writeText(file, document.dump(2) + "\n");
}

void eraseIfEmpty(OrderedJson& parent, const std::string& key) {
  if (parent.contains(key) && parent[key].empty()) parent.erase(key);
}

bool isOurHook(const OrderedJson& group) {
  if (!group.contains("hooks")) return false;
  for (const auto& hook : group["hooks"]) {
    const auto command = hook.value("command", "");
    if (command.find(kName) != std::string::npos && command.find(kHookMarker) != std::string::npos) return true;
  }
  return false;
}

void removeHooks(OrderedJson& document) {
  if (!document.contains("hooks")) return;
  auto& hooks = document["hooks"];
  Strings emptied;
  for (auto& [event, groups] : hooks.items()) {
    auto kept = OrderedJson::array();
    for (const auto& group : groups)
      if (!isOurHook(group)) kept.push_back(group);
    if (kept.empty() && !groups.empty()) emptied.push_back(event);
    groups = kept;
  }
  for (const auto& event : emptied) hooks.erase(event);
  eraseIfEmpty(document, "hooks");
}

void addHooks(OrderedJson& document, const std::string& provider, const std::vector<HookEvent>& events, int timeout) {
  removeHooks(document);
  const auto command = "\"" + programPath() + "\"" + kHookMarker + provider;
  for (const auto& event : events) {
    auto group = OrderedJson::object();
    if (!event.matcher.empty()) group["matcher"] = event.matcher;
    group["hooks"] = OrderedJson::array({{{"type", "command"}, {"command", command}, {"timeout", timeout}}});
    document["hooks"][event.name].push_back(group);
  }
}

void removeServer(OrderedJson& document, const std::string& section) {
  if (!document.contains(section)) return;
  document[section].erase(kName);
  eraseIfEmpty(document, section);
}

void addStandby(OrderedJson& document, const std::string& provider) {
  constexpr int secondsPerDay = 86400;
  const auto command = "\"" + programPath() + "\"" + kHookMarker + provider + " standby";
  document["hooks"]["Stop"].push_back(
      {{"hooks", OrderedJson::array({{{"type", "command"}, {"command", command}, {"asyncRewake", true}, {"timeout", secondsPerDay}}})}});
}

OrderedJson stdioServer() { return {{"command", programPath()}, {"args", {"mcp"}}}; }

std::string withoutBlock(std::string content) {
  const auto start = content.find(kBlockStart);
  const auto end = content.find(kBlockEnd);
  if (start == std::string::npos || end == std::string::npos) return content;
  content.erase(start, end + std::string(kBlockEnd).size() - start);
  while (content.ends_with("\n\n")) content.pop_back();
  return content == "\n" ? "" : content;
}

Provider claude() {
  const auto home = configHome("CLAUDE_CONFIG_DIR", ".claude");
  const auto settings = home / "settings.json";
  const std::string removeCommand = "claude mcp remove --scope user swarm-bus";
  return {"claude", home,
          [=] {
            editJson(settings, [](auto& document) {
              addHooks(document, "claude",
                       {{"SessionStart", ""},
                        {"SubagentStart", ""},
                        {"UserPromptSubmit", ""},
                        {"PreToolUse", "Edit|Write|MultiEdit|NotebookEdit|Bash|mcp__swarm.*"},
                        {"PostToolUse", ""},
                        {"Stop", ""},
                        {"SubagentStop", ""},
                        {"SessionEnd", ""}},
                       10);
              addStandby(document, "claude");
            });
            runQuietly(removeCommand);
            if (runQuietly("claude mcp add --scope user swarm-bus -- \"" + programPath() + "\" mcp") != 0)
              throw std::runtime_error("hooks added, but `claude mcp add` failed. Is claude on PATH?");
          },
          [=] {
            editJson(settings, removeHooks);
            runQuietly(removeCommand);
          }};
}

Provider codex() {
  const auto home = configHome("CODEX_HOME", ".codex");
  const auto config = home / "config.toml";
  const auto hooks = home / "hooks.json";
  return {"codex", home,
          [=] {
            auto content = withoutBlock(readText(config));
            if (!content.empty() && !content.ends_with('\n')) content += "\n";
            writeText(config, content + (content.empty() ? "" : "\n") + kBlockStart + "\n[mcp_servers.swarm-bus]\ncommand = " +
                                  Json(programPath()).dump() + "\nargs = [\"mcp\"]\n" + kBlockEnd + "\n");
            editJson(hooks, [](auto& document) {
              addHooks(document, "codex",
                       {{"SessionStart", ""},
                        {"SubagentStart", ""},
                        {"UserPromptSubmit", ""},
                        {"PreToolUse", "apply_patch|Edit|Write|Bash|mcp__swarm.*"},
                        {"PostToolUse", ""},
                        {"Stop", ""},
                        {"SubagentStop", ""},
                        {"SessionEnd", ""}},
                       10);
            });
          },
          [=] {
            if (fs::exists(config)) writeText(config, withoutBlock(readText(config)));
            if (fs::exists(hooks)) editJson(hooks, removeHooks);
          }};
}

Provider gemini() {
  const auto home = userHome() / ".gemini";
  const auto settings = home / "settings.json";
  return {"gemini", home,
          [=] {
            editJson(settings, [](auto& document) {
              document["mcpServers"][kName] = stdioServer();
              addHooks(document, "gemini",
                       {{"SessionStart", ""},
                        {"BeforeAgent", ""},
                        {"BeforeTool", "write_file|replace|run_shell_command|mcp_swarm.*"},
                        {"AfterTool", ""},
                        {"AfterAgent", ""},
                        {"SessionEnd", ""}},
                       10000);
            });
          },
          [=] {
            editJson(settings, [](auto& document) {
              removeServer(document, "mcpServers");
              removeHooks(document);
            });
          }};
}

Provider opencode() {
  const auto home = userHome() / ".config" / "opencode";
  const auto config = fs::exists(home / "opencode.jsonc") ? home / "opencode.jsonc" : home / "opencode.json";
  const auto guide = stateHome() / "guide.md";
  const auto forget = [guide](OrderedJson& document) {
    if (document.contains("mcp")) {
      auto& mcp = document["mcp"];
      if (mcp.contains("servers")) mcp["servers"].erase(kName);
      mcp.erase(kName);
      eraseIfEmpty(document, "mcp");
    }
    if (!document.contains("instructions")) return;
    auto kept = OrderedJson::array();
    for (const auto& file : document["instructions"])
      if (file != guide.generic_string()) kept.push_back(file);
    document["instructions"] = kept;
    eraseIfEmpty(document, "instructions");
  };
  return {"opencode", home,
          [=] {
            writeText(guide, agentGuide() + "\nCall bus_join first, subagents too. Check bus_inbox between steps.\n");
            editJson(config, [&](auto& document) {
              forget(document);
              OrderedJson server{{"type", "local"}, {"command", {programPath(), "mcp"}}};
              const bool nested = document.contains("mcp") && document["mcp"].contains("servers");
              if (nested) document["mcp"]["servers"][kName] = server;
              if (!nested) {
                server["enabled"] = true;
                document["mcp"][kName] = server;
              }
              document["instructions"].push_back(guide.generic_string());
            });
          },
          [=] { editJson(config, forget); }};
}

Provider cursor() {
  const auto home = userHome() / ".cursor";
  const auto config = home / "mcp.json";
  return {"cursor", home,
          [=] { editJson(config, [](auto& document) { document["mcpServers"][kName] = stdioServer(); }); },
          [=] { editJson(config, [](auto& document) { removeServer(document, "mcpServers"); }); }};
}

std::vector<SetupReport> forEachProvider(const std::string& only, const std::function<void(const Provider&)>& action) {
  std::vector<SetupReport> reports;
  for (const auto& provider : {claude(), codex(), gemini(), opencode(), cursor()}) {
    if (!only.empty() && only != provider.name) continue;
    if (!fs::exists(provider.home)) {
      reports.push_back({provider.name, "not installed, skipped"});
      continue;
    }
    try {
      action(provider);
      reports.push_back({provider.name, "ok"});
    } catch (const std::exception& error) {
      reports.push_back({provider.name, std::string("failed: ") + error.what()});
    }
  }
  if (reports.empty()) throw DomainError("Unknown provider: " + only);
  return reports;
}

}

std::vector<SetupReport> connectProviders(const std::string& only) {
  return forEachProvider(only, [](const auto& provider) { provider.connect(); });
}

std::vector<SetupReport> disconnectProviders(const std::string& only) {
  return forEachProvider(only, [](const auto& provider) { provider.disconnect(); });
}

}
