#include "check.hpp"
#include "domain/agent.hpp"
#include "domain/heavy_command_policy.hpp"
#include "domain/job_queue.hpp"
#include "domain/machine.hpp"
#include "domain/path_claim.hpp"
#include "domain/work_board.hpp"

using namespace swarm;

namespace {

void pathClaimsOverlap() {
  CHECK(PathClaim("src/auth").overlaps(PathClaim("src/auth/login.ts")));
  CHECK(!PathClaim("src/auth").overlaps(PathClaim("src/authors.ts")));
  CHECK(PathClaim("src/**/*.ts").overlaps(PathClaim("src/a/b.ts")));
  CHECK(PathClaim("src/**").overlaps(PathClaim("src/**/*.ts")));
  CHECK(!PathClaim("src/**/*.ts").overlaps(PathClaim("src/**/*.css")));
  CHECK(PathClaim(".").overlaps(PathClaim("README.md")));
}

void overlappingWorkWaitsAndThenStarts() {
  WorkBoard board;
  board.declare({.id = "w1", .agent = "a", .title = "Login", .paths = {"src/auth"}});
  const auto second = board.declare({.id = "w2", .agent = "b", .title = "Tokens", .paths = {"src/auth/token.ts"}});
  CHECK(second.work.status == WorkStatus::Blocked);
  CHECK(board.obstacleFor("b", "src/auth/token.ts")->id == "w1");

  const auto finished = board.revise("w1", {.status = WorkStatus::Done}, 1);
  CHECK(finished.unblocked.size() == 1);
  CHECK(board.get("w2").status == WorkStatus::Active);
}

void neededHelperIsReusedNotRewritten() {
  WorkBoard board;
  const auto consumer = board.declare({.id = "w1", .agent = "a", .title = "Invoice", .needs = {"date formatting helper"}});
  CHECK(consumer.work.status == WorkStatus::Active);
  const auto provider = board.declare({.id = "w2", .agent = "b", .title = "Dates", .provides = {"formatDate helper: date formatting"}});
  CHECK(provider.interested.size() == 1);
  const auto duplicate = board.declare({.id = "w3", .agent = "c", .title = "Calendar", .provides = {"date formatting"}});
  CHECK(duplicate.relations.front().kind == RelationKind::Duplicate);
  CHECK(duplicate.work.status == WorkStatus::Blocked);
}

void handedOverPathsUnblockThePartnerOnly() {
  WorkBoard board;
  board.declare({.id = "w1", .agent = "a", .title = "Auth", .paths = {"src/auth"}});
  board.declare({.id = "w2", .agent = "b", .title = "Tokens", .paths = {"src/auth/token.ts"}});
  board.declare({.id = "w3", .agent = "c", .title = "Expiry", .paths = {"src/auth/token.ts"}});
  const auto change = board.revise("w1", {.handedOver = Strings{"src/auth/token.ts"}}, 1);
  CHECK(change.unblocked.size() == 1 && change.unblocked.front().id == "w2");
  CHECK(board.get("w3").blockedBy == Strings{"w2"});
  CHECK(board.obstacleFor("a", "src/auth/token.ts")->id == "w2");
  CHECK(!board.obstacleFor("a", "src/auth/login.ts"));
}

void sharedGoalsAndOpenTasksAreSuggested() {
  WorkBoard board;
  board.declare({.id = "w1", .agent = "a", .title = "Cart page", .goal = "Checkout redesign"});
  board.declare({.id = "w2", .title = "Coupon field", .goal = "checkout redesign", .status = WorkStatus::Offered});
  const auto change = board.declare({.id = "w3", .agent = "b", .title = "Payment form", .goal = "redesign of checkouts"});
  CHECK(change.relations.size() == 2);
  CHECK(change.relations[0].kind == RelationKind::SharedGoal);
  CHECK(change.relations[1].kind == RelationKind::OpenTask);
  CHECK(change.work.status == WorkStatus::Active);
  CHECK(board.assign("w2", "b", 1).work.agent == "b");
}

void mutualWaitingIsImpossible() {
  WorkBoard board;
  board.declare({.id = "w1", .agent = "a", .title = "One", .paths = {"a"}});
  board.declare({.id = "w2", .agent = "b", .title = "Two", .paths = {"a", "b"}});
  const auto change = board.revise("w1", {.paths = Strings{"a", "b"}}, 1);
  CHECK(change.work.status == WorkStatus::Active);
}

void queueRespectsSlotsPriorityAndKeys() {
  JobQueue queue(2);
  queue.enqueue({.id = "j1", .exclusiveKey = "build", .createdAt = 1});
  queue.enqueue({.id = "j2", .exclusiveKey = "build", .createdAt = 2});
  queue.enqueue({.id = "j3", .createdAt = 3});
  queue.enqueue({.id = "j4", .createdAt = 4});
  queue.prioritize("j4", 1);
  const auto started = queue.startReady(false, 5);
  CHECK(started.size() == 2);
  CHECK(started[0].id == "j4" && started[1].id == "j1");

  queue.finish("j4", 0, 6);
  CHECK(queue.startReady(true, 6).empty());
  CHECK(queue.startReady(false, 6).front().id == "j3");
}

void limitsDecideWhetherLoadIsAllowed() {
  const MachineLimits limits{.slots = 2, .holdOnLoad = true, .cpuPercent = 70, .memoryPercent = MachineLimits::kUnlimitedPercent};
  CHECK(limits.allows({.cpuPercent = 70, .memoryPercent = 100}));
  CHECK(!limits.allows({.cpuPercent = 71, .memoryPercent = 10}));
  CHECK(MachineLimits{}.allows({.cpuPercent = 100, .memoryPercent = 100}));
}

void heavyCommandsAreRecognized() {
  CHECK(classifyHeavyCommand("cd app && npm test") == JobKind::Test);
  CHECK(classifyHeavyCommand("CI=1 pnpm run build:web") == JobKind::Build);
  CHECK(classifyHeavyCommand("terraform apply -auto-approve") == JobKind::Deploy);
  CHECK(!classifyHeavyCommand("git commit -m 'make tests faster'"));
  CHECK(!classifyHeavyCommand("cat Makefile"));
}

void sleepingAgentsAreWokenOnlyWhenItMatters() {
  Agent agent({.id = "a", .project = "p"});
  const Message chat{.kind = MessageKind::Agent, .from = "b", .to = "a"};
  const Message call{.kind = MessageKind::Agent, .from = "b", .to = "a", .urgency = Urgency::Wake};
  const Message order{.kind = MessageKind::User, .to = "a", .urgency = Urgency::Wake};
  agent.seen(1);
  CHECK(agent.reachOf(chat, 1) == Reach::AfterStep);
  agent.fallAsleep(2);
  CHECK(agent.reachOf(call, 2) == Reach::WhenContinued);
  agent.listen(2);
  CHECK(agent.reachOf(chat, 2) == Reach::WhenAwake);
  CHECK(agent.reachOf(call, 2) == Reach::Waking);
  for (int i = 0; i < Agent::kMaxWakesInRow; ++i) agent.wake(3);
  CHECK(!agent.isWokenBy(call));
  CHECK(agent.isWokenBy(order));
  agent.hearFromUser();
  CHECK(agent.isWokenBy(call));
}

}

int main() {
  sleepingAgentsAreWokenOnlyWhenItMatters();
  pathClaimsOverlap();
  overlappingWorkWaitsAndThenStarts();
  neededHelperIsReusedNotRewritten();
  handedOverPathsUnblockThePartnerOnly();
  sharedGoalsAndOpenTasksAreSuggested();
  mutualWaitingIsImpossible();
  queueRespectsSlotsPriorityAndKeys();
  limitsDecideWhetherLoadIsAllowed();
  heavyCommandsAreRecognized();
}
