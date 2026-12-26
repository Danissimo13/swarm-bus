#pragma once

#include "domain/common.hpp"

namespace swarm {

struct Note {
  static constexpr std::size_t kMaxTextLength = 600;

  std::string id;
  std::string project;
  std::string topic;
  std::string text;
  std::string agent;
  Millis at = 0;

  void validate() const {
    if (topic.empty() || text.empty()) throw DomainError("A note needs a topic and a text");
    if (text.size() > kMaxTextLength) throw DomainError("Keep notes under 600 characters");
  }
};

}
