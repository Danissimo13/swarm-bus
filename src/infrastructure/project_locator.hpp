#pragma once

#include <filesystem>
#include <string>

namespace swarm {

struct ProjectLocation {
  std::string root;
  std::string name;
  std::string worktree;
  std::string branch;
};

ProjectLocation locateProject(const std::filesystem::path& directory);
ProjectLocation locateSession(const std::filesystem::path& currentDirectory);
std::string relativeToWorktree(const ProjectLocation& location, const std::filesystem::path& file);

}
