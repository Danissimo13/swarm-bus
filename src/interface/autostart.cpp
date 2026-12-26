#include "interface/autostart.hpp"

#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>

#include "infrastructure/settings.hpp"
#include "infrastructure/system.hpp"

namespace swarm {
namespace {

namespace fs = std::filesystem;

void require(int exitCode, const std::string& action) {
  if (exitCode != 0) throw std::runtime_error("Cannot " + action);
}

[[maybe_unused]] void writeFile(const fs::path& file, const std::string& content) {
  fs::create_directories(file.parent_path());
  std::ofstream(file) << content;
}

#if defined(_WIN32)

const std::string kRunKey = R"(HKCU\Software\Microsoft\Windows\CurrentVersion\Run)";

#elif defined(__APPLE__)

fs::path launchAgent() { return userHome() / "Library/LaunchAgents/dev.swarm-bus.plist"; }

#else

fs::path systemdUnit() { return userHome() / ".config/systemd/user/swarm-bus.service"; }

#endif

}

#if defined(_WIN32)

void enableAutostart() {
  require(runQuietly("reg add \"" + kRunKey + "\" /f /v swarm-bus /t REG_SZ /d \"\\\"" + executablePath().string() +
                     "\\\" start\""),
          "register autostart");
}

void disableAutostart() { runQuietly("reg delete \"" + kRunKey + "\" /f /v swarm-bus"); }

#elif defined(__APPLE__)

void enableAutostart() {
  writeFile(launchAgent(), R"(<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
  <key>Label</key><string>dev.swarm-bus</string>
  <key>ProgramArguments</key><array><string>)" +
                               executablePath().string() + R"(</string><string>serve</string></array>
  <key>RunAtLoad</key><true/>
  <key>ProcessType</key><string>Background</string>
</dict>
</plist>
)");
  runQuietly("launchctl unload '" + launchAgent().string() + "'");
  require(runQuietly("launchctl load -w '" + launchAgent().string() + "'"), "load the launch agent");
}

void disableAutostart() {
  if (!fs::exists(launchAgent())) return;
  runQuietly("launchctl unload -w '" + launchAgent().string() + "'");
  fs::remove(launchAgent());
}

#else

void enableAutostart() {
  writeFile(systemdUnit(), "[Unit]\nDescription=swarm-bus\n\n[Service]\nExecStart=\"" + executablePath().string() +
                               "\" serve\n\n[Install]\nWantedBy=default.target\n");
  require(runQuietly("systemctl --user daemon-reload && systemctl --user enable --now swarm-bus"),
          "enable the systemd user service");
}

void disableAutostart() {
  if (!fs::exists(systemdUnit())) return;
  runQuietly("systemctl --user disable --now swarm-bus");
  fs::remove(systemdUnit());
}

#endif

}
