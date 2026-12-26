#include "domain/heavy_command_policy.hpp"

#include <regex>

namespace swarm {
namespace {

std::regex commandPattern(const std::string& alternatives) {
  static const std::string start = R"((^|[;&|(\n])\s*([A-Za-z_][A-Za-z0-9_]*=\S*\s+)*((npx|bunx|sudo|time|uv run|poetry run|pnpm exec|yarn exec)\s+)*)";
  return std::regex(start + "(" + alternatives + R"()(?=$|[\s;&|):]))", std::regex::optimize);
}

}

std::optional<JobKind> classifyHeavyCommand(const std::string& command) {
  static const auto deploy = commandPattern(
      R"((npm|pnpm|yarn|bun)( run)? deploy|terraform apply|pulumi up|kubectl apply|helm (install|upgrade)|vercel( deploy)?|netlify deploy|fly deploy|flyctl deploy|wrangler deploy|docker push|firebase deploy)");
  static const auto test = commandPattern(
      R"((npm|pnpm|yarn|bun)( run)? (test|e2e)|cargo (test|nextest|bench)|go test|dotnet test|mvn (test|verify)|(\./)?gradlew? (test|check)|pytest|python3? -m pytest|vitest|jest|playwright test|cypress run|ctest|swift test|flutter test|mix test|bundle exec rspec|rspec|make (test|check)|xcodebuild test|tox)");
  static const auto build = commandPattern(
      R"((npm|pnpm|yarn|bun)( run)? build|cargo (build|clippy)|go build|dotnet (build|publish)|mvn (package|install|compile)|(\./)?gradlew? (build|assemble\w*)|cmake --build|make|ninja|bazel (build|test)|docker (build|buildx build|compose build)|docker compose build|xcodebuild|swift build|flutter build|next build|vite build|turbo( run)? \w+|nx \S+)");
  if (std::regex_search(command, deploy)) return JobKind::Deploy;
  if (std::regex_search(command, test)) return JobKind::Test;
  if (std::regex_search(command, build)) return JobKind::Build;
  return std::nullopt;
}

}
