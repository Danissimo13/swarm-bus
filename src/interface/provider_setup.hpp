#pragma once

#include <string>
#include <vector>

namespace swarm {

struct SetupReport {
  std::string provider;
  std::string outcome;
};

std::vector<SetupReport> connectProviders(const std::string& only);
std::vector<SetupReport> disconnectProviders(const std::string& only);

}
