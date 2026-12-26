#pragma once

#include <string>

#include "infrastructure/bus_client.hpp"

namespace swarm {

Json handleHook(const BusClient& client, const std::string& provider, const Json& input);

}
