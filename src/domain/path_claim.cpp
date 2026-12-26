#include "domain/path_claim.hpp"

#include <algorithm>
#include <string_view>

namespace swarm {
namespace {

std::string normalized(std::string path) {
  std::replace(path.begin(), path.end(), '\\', '/');
  while (path.starts_with("./")) path.erase(0, 2);
  while (path.size() > 1 && path.ends_with('/')) path.pop_back();
  return path == "." ? "**" : path;
}

bool isSameOrInside(const std::string& path, const std::string& directory) {
  return path == directory || path.starts_with(directory + "/");
}

bool globMatches(std::string_view pattern, std::string_view path) {
  if (pattern.empty()) return path.empty();
  if (pattern.starts_with("**/") && globMatches(pattern.substr(3), path)) return true;
  if (pattern.starts_with("**")) {
    const auto rest = pattern.substr(2);
    for (std::size_t i = 0; i <= path.size(); ++i)
      if (globMatches(rest, path.substr(i))) return true;
    return false;
  }
  if (pattern.front() == '*') {
    const auto rest = pattern.substr(1);
    for (std::size_t i = 0; i <= path.size(); ++i) {
      if (globMatches(rest, path.substr(i))) return true;
      if (i < path.size() && path[i] == '/') return false;
    }
    return false;
  }
  if (path.empty()) return false;
  const bool sameCharacter = pattern.front() == path.front() || (pattern.front() == '?' && path.front() != '/');
  return sameCharacter && globMatches(pattern.substr(1), path.substr(1));
}

bool eitherStartsWith(const std::string& a, const std::string& b) {
  return a.starts_with(b) || b.starts_with(a);
}

bool eitherEndsWith(const std::string& a, const std::string& b) {
  return a.ends_with(b) || b.ends_with(a);
}

}

PathClaim::PathClaim(const std::string& pattern) : pattern_(normalized(pattern)) {
  prefix_ = pattern_.substr(0, pattern_.find_first_of("*?"));
  const auto lastWildcard = pattern_.find_last_of("*?");
  if (lastWildcard != std::string::npos) suffix_ = pattern_.substr(lastWildcard + 1);
}

bool PathClaim::covers(const std::string& path) const {
  const auto target = normalized(path);
  return isGlob() ? globMatches(pattern_, target) : isSameOrInside(target, pattern_);
}

bool PathClaim::contains(const PathClaim& other) const {
  if (pattern_ == other.pattern_) return true;
  if (isGlob()) return !other.isGlob() && covers(other.pattern_);
  return isSameOrInside(other.pattern_, pattern_);
}

bool PathClaim::overlaps(const PathClaim& other) const {
  if (isGlob() && other.isGlob())
    return eitherStartsWith(prefix_, other.prefix_) && eitherEndsWith(suffix_, other.suffix_);
  if (isGlob()) return covers(other.pattern_) || prefix_.starts_with(other.pattern_ + "/");
  if (other.isGlob()) return other.overlaps(*this);
  return isSameOrInside(pattern_, other.pattern_) || isSameOrInside(other.pattern_, pattern_);
}

}
