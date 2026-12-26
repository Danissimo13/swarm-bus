#include "domain/work_board.hpp"

#include <algorithm>

#include "domain/path_claim.hpp"
#include "domain/text_similarity.hpp"

namespace swarm {
namespace {

constexpr double kSimilarTitle = 0.5;

constexpr double kSimilarGoal = 0.5;

bool isHandedOver(const PathClaim& claim, const Strings& handedOver) {
  return std::any_of(handedOver.begin(), handedOver.end(),
                     [&](const auto& path) { return PathClaim(path).contains(claim); });
}

std::string firstSameThing(const Strings& names, const Strings& others) {
  for (const auto& name : names)
    for (const auto& other : others)
      if (namesSameThing(name, other)) return other;
  return {};
}

Relation relate(RelationKind kind, const Work& other, const std::string& subject, bool blocking) {
  return {kind, other.id, other.agent, other.title, subject, other.result, blocking};
}

template <typename T>
void replaceIfGiven(T& target, const std::optional<T>& value) {
  if (value) target = *value;
}

}

bool Work::covers(const std::string& path) const {
  const auto matches = [&](const auto& claim) { return PathClaim(claim).covers(path); };
  return std::any_of(paths.begin(), paths.end(), matches) && std::none_of(handedOver.begin(), handedOver.end(), matches);
}

std::string Work::overlapWith(const Work& other) const {
  for (const auto& path : paths) {
    const PathClaim mine(path);
    if (isHandedOver(mine, other.handedOver)) continue;
    for (const auto& otherPath : other.paths) {
      const PathClaim theirs(otherPath);
      if (mine.overlaps(theirs) && !isHandedOver(theirs, handedOver)) return path;
    }
  }
  return {};
}

void WorkBoard::restore(Work work) {
  const auto id = work.id;
  works_.insert_or_assign(id, std::move(work));
}

const Work& WorkBoard::get(const std::string& id) const {
  const auto found = works_.find(id);
  if (found == works_.end()) throw DomainError("Unknown work: " + id);
  return found->second;
}

Work& WorkBoard::mutableWork(const std::string& id) { return const_cast<Work&>(get(id)); }

BoardChange WorkBoard::declare(Work work) {
  const auto relations = relationsOf(work);
  applyBlockers(work, relations);
  restore(work);
  return {.work = work, .relations = relations, .interested = interestedIn(work), .statusChanged = true};
}

BoardChange WorkBoard::revise(const std::string& id, const WorkRevision& revision, Millis now) {
  auto& work = mutableWork(id);
  const auto statusBefore = work.status;
  replaceIfGiven(work.title, revision.title);
  replaceIfGiven(work.details, revision.details);
  replaceIfGiven(work.result, revision.result);
  replaceIfGiven(work.goal, revision.goal);
  replaceIfGiven(work.team, revision.team);
  replaceIfGiven(work.paths, revision.paths);
  replaceIfGiven(work.handedOver, revision.handedOver);
  replaceIfGiven(work.provides, revision.provides);
  replaceIfGiven(work.needs, revision.needs);
  replaceIfGiven(work.status, revision.status);
  work.updatedAt = now;

  BoardChange change;
  const bool claimsChanged = revision.status || revision.paths || revision.provides || revision.needs;
  if (!work.isOpen()) work.blockedBy.clear();
  if (work.isOpen() && claimsChanged) {
    change.relations = relationsOf(work);
    applyBlockers(work, change.relations);
  }
  if (claimsChanged && work.status != WorkStatus::Abandoned) change.interested = interestedIn(work);
  releaseWaitingFor(id, now, change);
  change.work = work;
  change.statusChanged = work.status != statusBefore;
  return change;
}

BoardChange WorkBoard::offer(const std::string& id, Millis now) {
  auto& work = mutableWork(id);
  if (!work.isOpen()) throw DomainError("Work is already closed: " + id);
  work.offeredBy = work.agent;
  work.agent.clear();
  work.blockedBy.clear();
  work.status = WorkStatus::Offered;
  work.updatedAt = now;
  BoardChange change{.statusChanged = true};
  releaseWaitingFor(id, now, change);
  change.work = work;
  return change;
}

BoardChange WorkBoard::assign(const std::string& id, const std::string& agent, Millis now) {
  auto& work = mutableWork(id);
  if (!work.isOffered()) throw DomainError("Work " + id + " is not an open task");
  work.agent = agent;
  work.status = WorkStatus::Active;
  work.updatedAt = now;
  const auto relations = relationsOf(work);
  applyBlockers(work, relations);
  return {.work = work, .relations = relations, .interested = interestedIn(work), .statusChanged = true};
}

BoardChange WorkBoard::forceStart(const std::string& id, Millis now) {
  auto& work = mutableWork(id);
  if (!work.isOpen()) throw DomainError("Work is already closed: " + id);
  if (work.isOffered()) throw DomainError("Nobody has taken this task yet");
  work.blockedBy.clear();
  work.status = WorkStatus::Active;
  work.updatedAt = now;
  return {.work = work, .statusChanged = true};
}

Work WorkBoard::extendClaim(const std::string& id, const std::string& path, Millis now) {
  auto& work = mutableWork(id);
  std::erase_if(work.handedOver, [&](const auto& handed) { return PathClaim(handed).covers(path); });
  if (!work.covers(path)) work.paths.push_back(path);
  work.updatedAt = now;
  return work;
}

std::vector<Work> WorkBoard::openWorksOf(const std::string& agent) const {
  std::vector<Work> open;
  for (const auto& [id, work] : works_)
    if (work.agent == agent && work.isOpen()) open.push_back(work);
  std::sort(open.begin(), open.end(), [](const auto& a, const auto& b) { return a.createdAt > b.createdAt; });
  return open;
}

const Work* WorkBoard::activeWorkCovering(const std::string& agent, const std::string& path) const {
  for (const auto& [id, work] : works_)
    if (work.agent == agent && work.status == WorkStatus::Active && work.covers(path)) return &work;
  return nullptr;
}

std::optional<Work> WorkBoard::obstacleFor(const std::string& agent, const std::string& path) const {
  if (activeWorkCovering(agent, path)) return std::nullopt;
  for (const auto& [id, work] : works_)
    if (work.agent != agent && work.status == WorkStatus::Active && work.covers(path)) return work;
  for (const auto& work : openWorksOf(agent))
    if (work.status == WorkStatus::Blocked && work.covers(path)) return get(work.blockedBy.front());
  return std::nullopt;
}

std::vector<Relation> WorkBoard::relationsOf(const Work& work) const {
  std::vector<Relation> relations;
  for (const auto& [id, other] : works_) {
    if (id == work.id || other.agent == work.agent || other.status == WorkStatus::Abandoned) continue;
    for (auto relation : relationsBetween(work, other)) {
      relation.blocking = relation.blocking && !waitsFor(id, work.id);
      relations.push_back(relation);
    }
  }
  return relations;
}

std::vector<Relation> WorkBoard::relationsBetween(const Work& work, const Work& other) const {
  const auto duplicate = firstSameThing(work.provides, other.provides);
  const auto needed = firstSameThing(work.needs, other.provides);
  const bool sameGoal = similarity(work.goal, other.goal) >= kSimilarGoal;
  const bool sameTitle = similarity(work.title, other.title) >= kSimilarTitle;
  if (other.isOffered()) {
    const bool related = !duplicate.empty() || !needed.empty() || sameGoal || sameTitle;
    return related ? std::vector{relate(RelationKind::OpenTask, other, other.title, false)} : std::vector<Relation>{};
  }

  std::vector<Relation> relations;
  if (!duplicate.empty()) {
    relations.push_back(relate(RelationKind::Duplicate, other, duplicate, other.isOpen()));
  } else if (!needed.empty()) {
    relations.push_back(relate(other.isOpen() ? RelationKind::Dependency : RelationKind::Reusable, other, needed, other.isOpen()));
  } else if (const auto path = work.overlapWith(other); other.isOpen() && !path.empty()) {
    relations.push_back(relate(RelationKind::PathOverlap, other, path, other.holdsPaths()));
  }
  const bool sameTeam = !work.team.empty() && work.team == other.team;
  if (!other.isOpen() || sameTeam) return relations;
  if (sameGoal) relations.push_back(relate(RelationKind::SharedGoal, other, other.goal, false));
  else if (sameTitle && relations.empty()) relations.push_back(relate(RelationKind::Similar, other, other.title, false));
  return relations;
}

bool WorkBoard::isStillBlocking(const Work& blocker, const Work& waiting) const {
  const auto relations = relationsBetween(waiting, blocker);
  return blocker.status != WorkStatus::Abandoned &&
         std::any_of(relations.begin(), relations.end(), [](const auto& relation) { return relation.blocking; });
}

void WorkBoard::applyBlockers(Work& work, const std::vector<Relation>& relations) {
  work.blockedBy.clear();
  if (work.status == WorkStatus::Planned || work.isOffered()) return;
  for (const auto& relation : relations)
    if (relation.blocking) work.blockedBy.push_back(relation.work);
  work.status = work.blockedBy.empty() ? WorkStatus::Active : WorkStatus::Blocked;
}

void WorkBoard::releaseWaitingFor(const std::string& id, Millis now, BoardChange& change) {
  const auto& blocker = get(id);
  for (auto& [otherId, work] : works_) {
    const bool waits = std::count(work.blockedBy.begin(), work.blockedBy.end(), id) > 0;
    if (!waits || isStillBlocking(blocker, work)) continue;
    applyBlockers(work, relationsOf(work));
    work.updatedAt = now;
    (work.status == WorkStatus::Active ? change.unblocked : change.stillBlocked).push_back(work);
  }
}

std::vector<Work> WorkBoard::interestedIn(const Work& work) const {
  std::vector<Work> interested;
  for (const auto& [id, other] : works_) {
    const bool foreignOpenWork = other.agent != work.agent && other.isOpen() && !other.isOffered();
    if (foreignOpenWork && !firstSameThing(other.needs, work.provides).empty()) interested.push_back(other);
  }
  return interested;
}

bool WorkBoard::waitsFor(const std::string& waiting, const std::string& target) const {
  const auto found = works_.find(waiting);
  if (found == works_.end()) return false;
  const auto& blockers = found->second.blockedBy;
  return std::any_of(blockers.begin(), blockers.end(),
                     [&](const auto& blocker) { return blocker == target || waitsFor(blocker, target); });
}

}
