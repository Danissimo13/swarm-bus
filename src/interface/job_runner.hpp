#pragma once

#include <string>
#include <vector>

#include "infrastructure/bus_client.hpp"

namespace swarm {

struct RunOptions {
  JobKind kind = JobKind::Other;
  std::string agent;
  std::string label;
  std::string exclusiveKey;
  int weight = 1;
  std::vector<std::string> command;
};

int runAsJob(const BusClient& client, const RunOptions& options);
Json jobRequest(const RunOptions& options);

}
