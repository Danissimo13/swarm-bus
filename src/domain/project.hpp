#pragma once

#include "domain/common.hpp"

namespace swarm {

struct Project {
  std::string id;
  std::string name;
  std::string root;
  Millis lastActiveAt = 0;
};

}
