#pragma once

#include <filesystem>
#include <string>

#include "application/ports.hpp"

namespace swarm {

struct Settings {
  int commandPort = 47801;
  int eventPort = 47802;
  int webPort = 47800;
  bool lan = false;
  bool guardJobs = true;
  MachineLimits limits;
  std::string token;

  std::string commandEndpoint() const { return "tcp://127.0.0.1:" + std::to_string(commandPort); }
  std::string eventEndpoint() const { return "tcp://127.0.0.1:" + std::to_string(eventPort); }
};

std::filesystem::path userHome();
std::filesystem::path stateHome();
Settings loadSettings();
void saveSettings(const Settings& settings);

class SettingsLimitsStore : public LimitsStore {
 public:
  void save(const MachineLimits& limits) override;
};

}
