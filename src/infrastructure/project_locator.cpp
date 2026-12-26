#include "infrastructure/project_locator.hpp"

#include <fstream>

namespace swarm {
namespace {

namespace fs = std::filesystem;

std::string firstLine(const fs::path& file) {
  std::ifstream stream(file);
  std::string line;
  std::getline(stream, line);
  if (line.ends_with('\r')) line.pop_back();
  return line;
}

std::string withoutPrefix(const std::string& text, const std::string& prefix) {
  return text.starts_with(prefix) ? text.substr(prefix.size()) : text;
}

fs::path gitDirectoryOf(const fs::path& worktree) {
  const auto dotGit = worktree / ".git";
  if (fs::is_directory(dotGit)) return dotGit;
  return fs::weakly_canonical(worktree / withoutPrefix(firstLine(dotGit), "gitdir: "));
}

fs::path commonDirectoryOf(const fs::path& gitDirectory) {
  const auto pointer = firstLine(gitDirectory / "commondir");
  return pointer.empty() ? gitDirectory : fs::weakly_canonical(gitDirectory / pointer);
}

fs::path findWorktree(fs::path directory) {
  while (!fs::exists(directory / ".git")) {
    if (directory == directory.parent_path()) return {};
    directory = directory.parent_path();
  }
  return directory;
}

}

ProjectLocation locateProject(const fs::path& directory) {
  const auto start = fs::weakly_canonical(directory);
  const auto worktree = findWorktree(start);
  if (worktree.empty()) return {start.generic_string(), start.filename().string(), start.generic_string(), ""};

  const auto gitDirectory = gitDirectoryOf(worktree);
  const auto common = commonDirectoryOf(gitDirectory);
  const auto root = common.filename() == ".git" ? common.parent_path() : common;
  return {root.generic_string(), root.filename().string(), worktree.generic_string(),
          withoutPrefix(firstLine(gitDirectory / "HEAD"), "ref: refs/heads/")};
}

std::string relativeToWorktree(const ProjectLocation& location, const fs::path& file) {
  const auto relative = fs::weakly_canonical(file).lexically_relative(location.worktree).generic_string();
  return relative.starts_with("..") ? std::string() : relative;
}

}
