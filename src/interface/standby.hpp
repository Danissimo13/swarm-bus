#pragma once

#include "infrastructure/bus_client.hpp"

namespace swarm {

int standByWhileAsleep(const BusClient& client, const std::string& provider, const Json& input);

}
