#pragma once

#include <string>

#include "infrastructure/serialization.hpp"

namespace swarm {

std::string agentGuide();
std::string runCommand();
std::string describeBriefing(const Json& briefing);
std::string describeMessages(const Json& messages);
std::string describeReceipt(const Json& sent);
std::string describeDirectory(const Json& agents);
std::string describeWait(const Json& report);
std::string describeFinishedWait(const Json& work, WaitOutcome outcome);
std::string describeUnfinishedWait();
bool willBeReadSoon(const Json& sent);
std::string describePresence(const Json& agent);
std::string describeChange(const Json& change);
std::string describeWork(const Json& work);
std::string describeHolder(const Json& claim, const std::string& path);

}
