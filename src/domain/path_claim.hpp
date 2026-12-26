#pragma once

#include <string>

namespace swarm {

class PathClaim {
 public:
  explicit PathClaim(const std::string& pattern);

  const std::string& pattern() const { return pattern_; }
  bool covers(const std::string& path) const;
  bool contains(const PathClaim& other) const;
  bool overlaps(const PathClaim& other) const;

 private:
  bool isGlob() const { return prefix_.size() != pattern_.size(); }

  std::string pattern_;
  std::string prefix_;
  std::string suffix_;
};

}
