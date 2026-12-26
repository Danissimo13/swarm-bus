#include "infrastructure/settings.hpp"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <random>
#include <thread>

#include "infrastructure/serialization.hpp"

namespace swarm {

NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(Settings, commandPort, eventPort, webPort, lan, guardJobs, limits, token)

namespace {

namespace fs = std::filesystem;

fs::path settingsFile() { return stateHome() / "config.json"; }

std::string environment(const char* name) {
  const char* value = std::getenv(name);
  return value ? value : "";
}

std::string randomToken() {
  static constexpr char digits[] = "0123456789abcdef";
  std::random_device source;
  std::string token;
  for (int i = 0; i < 40; ++i) token.push_back(digits[source() % 16]);
  return token;
}

Settings initialSettings() {
  Settings settings;
  settings.limits.slots = std::max(1, static_cast<int>(std::thread::hardware_concurrency()) / 4);
  settings.token = randomToken();
  return settings;
}

fs::path writePrivately(const Settings& settings) {
  const auto draft = settingsFile().replace_extension(randomToken());
  std::ofstream(draft).close();
  fs::permissions(draft, fs::perms::owner_read | fs::perms::owner_write);
  std::ofstream(draft) << toText(settings, 2) << "\n";
  return draft;
}

void createOnce() {
  const auto draft = writePrivately(initialSettings());
  std::error_code alreadyCreatedByAnotherProcess;
  fs::create_hard_link(draft, settingsFile(), alreadyCreatedByAnotherProcess);
  fs::remove(draft);
}

}

fs::path userHome() {
#ifdef _WIN32
  return environment("USERPROFILE");
#else
  return environment("HOME");
#endif
}

fs::path stateHome() {
  const auto overridden = environment("SWARM_BUS_HOME");
  const auto home = overridden.empty() ? userHome() / ".swarm-bus" : fs::path(overridden);
  if (fs::create_directories(home)) fs::permissions(home, fs::perms::owner_all);
  return home;
}

Settings loadSettings() {
  if (!fs::exists(settingsFile())) createOnce();
  std::ifstream file(settingsFile());
  return Json::parse(file).get<Settings>();
}

void saveSettings(const Settings& settings) { fs::rename(writePrivately(settings), settingsFile()); }

void SettingsLimitsStore::save(const MachineLimits& limits) {
  auto settings = loadSettings();
  settings.limits = limits;
  saveSettings(settings);
}

}
