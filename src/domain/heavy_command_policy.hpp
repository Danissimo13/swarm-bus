#pragma once

#include <optional>
#include <string>

namespace swarm {

enum class JobKind { Test, Build, Deploy, Other };

std::optional<JobKind> classifyHeavyCommand(const std::string& command);

}
