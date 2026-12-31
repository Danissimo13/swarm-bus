#pragma once

#include <string>

#include "infrastructure/bus_client.hpp"

namespace swarm {

std::string agentKey(const std::string& provider, const Json& input);
Json handleHook(const BusClient& client, const std::string& provider, const Json& input);

}
