#include "application/work_coordinator.hpp"

#include <algorithm>

namespace swarm {
namespace {

std::string labelOf(const Work& work) { return work.id + " \"" + work.title + "\""; }

std::string outcomeOf(const Work& work) {
  if (work.status == WorkStatus::Abandoned) return " was abandoned";
  if (work.status == WorkStatus::Offered) return " is an open task now, take it with bus_take if you need it";
  if (work.status != WorkStatus::Done) return " released what you were waiting for";
  auto result = work.result;
  while (result.ends_with('.')) result.pop_back();
  return " is done" + (result.empty() ? std::string() : ": " + result);
}

void addMissing(Strings& target, const Strings& items) {
  for (const auto& item : items)
    if (std::find(target.begin(), target.end(), item) == target.end()) target.push_back(item);
}

std::string eventTextFor(const Work& work) {
  switch (work.status) {
    case WorkStatus::Planned: return "plans " + labelOf(work);
    case WorkStatus::Active: return "works on " + labelOf(work);
    case WorkStatus::Blocked: return "waits to start " + labelOf(work);
    case WorkStatus::Offered: return "offers " + labelOf(work);
    case WorkStatus::Done: return "finished " + labelOf(work) + (work.result.empty() ? "" : ": " + work.result);
    case WorkStatus::Abandoned: return "abandoned " + labelOf(work);
  }
  return {};
}

}

void WorkCoordinator::restore(std::vector<Work> works) {
  for (auto& work : works) boardOf(work.project).restore(work);
}

Work WorkCoordinator::draft(const std::string& project, const WorkDeclaration& declaration) {
  if (declaration.title.empty()) throw DomainError("Work title is required");
  return {.id = newWorkId(),
          .project = project,
          .agent = declaration.agent,
          .title = declaration.title,
          .details = declaration.details,
          .goal = declaration.goal,
          .team = declaration.team,
          .paths = declaration.paths,
          .provides = declaration.provides,
          .needs = declaration.needs,
          .status = declaration.planned ? WorkStatus::Planned : WorkStatus::Active,
          .createdAt = context_.now(),
          .updatedAt = context_.now()};
}

BoardChange WorkCoordinator::announce(const WorkDeclaration& declaration) {
  const auto& project = agents_.get(declaration.agent).project;
  const auto change = boardOf(project).declare(draft(project, declaration));
  publish(change);
  tellOwnersOfRelated(change);
  return change;
}

BoardChange WorkCoordinator::update(const std::string& agent, const std::string& workId, const WorkRevision& revision) {
  if (!isOwnedBy(workId, agent)) throw DomainError("Work " + workId + " is closed or belongs to another agent");
  const auto change = revise(workId, revision);
  if (revision.goal) tellOwnersOfRelated(change);
  return change;
}

Work WorkCoordinator::offerNew(const std::string& project, const WorkDeclaration& declaration) {
  auto task = draft(project, declaration);
  task.status = WorkStatus::Offered;
  task.offeredBy = declaration.agent;
  task.agent.clear();
  const auto change = boardOf(project).declare(task);
  publish(change);
  const bool byUser = declaration.agent.empty();
  if (byUser)
    messages_.post({.bus = project,
                    .kind = MessageKind::User,
                    .text = "New task " + labelOf(task) + (task.details.empty() ? "" : ": " + task.details) +
                            ". One agent that is free, or whose goal it fits, should take it with bus_take."});
  else
    tellOwnersOfRelated(change);
  return change.work;
}

Work WorkCoordinator::handOff(const std::string& agent, const std::string& workId, const std::string& details,
                              const std::string& to) {
  if (!isOwnedBy(workId, agent)) throw DomainError("Work " + workId + " is closed or belongs to another agent");
  if (!to.empty() && agents_.get(to).project != get(workId).project) throw DomainError("Agent " + to + " is in another project");
  if (!details.empty()) revise(workId, {.details = details});
  const auto change = boardHolding(workId).offer(workId, context_.now());
  publish(change);
  if (!to.empty())
    messages_.notify(change.work.project, to,
                     agents_.displayName(agent) + " asks you to continue " + labelOf(change.work) + ": " +
                         change.work.details + ". Take it with bus_take if it fits your task.", Urgency::Wake);
  return change.work;
}

BoardChange WorkCoordinator::take(const std::string& agent, const std::string& workId) {
  if (get(workId).project != agents_.get(agent).project) throw DomainError("Work " + workId + " belongs to another project");
  const auto change = boardHolding(workId).assign(workId, agent, context_.now());
  publish(change);
  tellOwnersOfRelated(change);
  if (agents_.isOnline(change.work.offeredBy) && change.work.offeredBy != agent)
    messages_.notify(change.work.project, change.work.offeredBy,
                     agents_.displayName(agent) + " took your task " + labelOf(change.work) + ".");
  return change;
}

Work WorkCoordinator::share(const SharedWork& shared) {
  const auto owned = get(shared.work);
  const auto team = owned.team.empty() ? "t" + std::to_string(context_.nextSequence()) : owned.team;
  const auto goal = owned.goal.empty() ? owned.title : owned.goal;
  auto partnerWork = shared.partnerWork;
  if (!partnerWork.empty() && isOwnedBy(partnerWork, shared.partner)) {
    auto paths = get(partnerWork).paths;
    addMissing(paths, shared.paths);
    revise(partnerWork, {.goal = goal, .team = team, .paths = paths});
  } else {
    const WorkDeclaration part{
        .agent = shared.partner, .title = shared.title, .goal = goal, .team = team, .paths = shared.paths};
    const auto change = boardOf(owned.project).declare(draft(owned.project, part));
    publish(change);
    partnerWork = change.work.id;
  }
  auto handedOver = owned.handedOver;
  addMissing(handedOver, shared.paths);
  revise(owned.id, {.goal = goal, .team = team, .handedOver = handedOver});
  return get(partnerWork);
}

BoardChange WorkCoordinator::revise(const std::string& workId, const WorkRevision& revision) {
  const auto change = boardHolding(workId).revise(workId, revision, context_.now());
  publish(change);
  return change;
}

std::optional<Work> WorkCoordinator::claimForEdit(const std::string& agentId, const std::string& path) {
  const auto& agent = agents_.get(agentId);
  auto& board = boardOf(agent.project);
  if (auto obstacle = board.obstacleFor(agentId, path)) return obstacle;
  if (board.activeWorkCovering(agentId, path)) return std::nullopt;

  const auto open = board.openWorksOf(agentId);
  const auto active = std::find_if(open.begin(), open.end(),
                                   [](const auto& work) { return work.status == WorkStatus::Active; });
  if (active != open.end()) {
    persist(board.extendClaim(active->id, path, context_.now()));
    return std::nullopt;
  }
  Work work{.id = newWorkId(),
            .project = agent.project,
            .agent = agentId,
            .title = "Unannounced edits",
            .paths = {path},
            .implicit = true,
            .createdAt = context_.now(),
            .updatedAt = context_.now()};
  publish(board.declare(work));
  return std::nullopt;
}

void WorkCoordinator::startByUser(const std::string& workId) {
  const auto change = boardHolding(workId).forceStart(workId, context_.now());
  publish(change);
  tell(change.work, "User unblocked your work " + labelOf(change.work) + ". Start it now.", Urgency::Wake);
}

void WorkCoordinator::abandonByUser(const std::string& workId) {
  const auto work = get(workId);
  if (!work.isOpen()) throw DomainError("Work is already closed: " + workId);
  close(work, WorkStatus::Abandoned);
  tell(work, "User cancelled your work " + labelOf(work) + ". Stop it and release its files.", Urgency::Interrupt);
}

void WorkCoordinator::finishImplicitWork(const std::string& agent) {
  for (const auto& work : boardOf(agents_.get(agent).project).openWorksOf(agent))
    if (work.implicit) close(work, WorkStatus::Done);
}

void WorkCoordinator::abandonAllOf(const std::string& agent) {
  for (const auto& work : boardOf(agents_.get(agent).project).openWorksOf(agent))
    close(work, work.implicit ? WorkStatus::Done : WorkStatus::Abandoned);
}

void WorkCoordinator::close(const Work& work, WorkStatus status) {
  revise(work.id, {.status = status});
}

void WorkCoordinator::publish(const BoardChange& change) {
  const auto& work = change.work;
  persist(work);
  const auto author = work.isOffered() ? work.offeredBy : work.agent;
  if (change.statusChanged && !author.empty()) messages_.record(work.project, author, eventTextFor(work));
  for (const auto& waiting : change.stillBlocked) persist(waiting);
  for (const auto& released : change.unblocked) {
    persist(released);
    tell(released, labelOf(work) + outcomeOf(work) + ". Your work " + labelOf(released) +
                       " is unblocked. Pull or re-read the changed files, then start.", Urgency::Wake);
  }
  tellInterested(change);
  if (change.statusChanged && work.status == WorkStatus::Done && !work.team.empty()) tellTeam(work);
}

void WorkCoordinator::tell(const Work& work, const std::string& text, Urgency urgency) {
  if (!work.agent.empty()) messages_.notify(work.project, work.agent, text, urgency);
}

void WorkCoordinator::tellOwnersOfRelated(const BoardChange& change) {
  const auto author = agents_.displayName(change.work.isOffered() ? change.work.offeredBy : change.work.agent);
  std::map<std::string, std::string> newsByWork;
  for (const auto& relation : change.relations) {
    auto& news = newsByWork[relation.work];
    if (relation.blocking)
      news += " It waits for your " + relation.work + " because of " + relation.subject +
              ". Finish that part early, or narrow your paths with bus_update.";
    if (relation.kind == RelationKind::SharedGoal || relation.kind == RelationKind::Similar)
      news += " It aims at the same thing as your " + relation.work + " \"" + relation.title +
              "\". If splitting saves time, agree with bus_propose or bus_send.";
  }
  for (const auto& [workId, news] : newsByWork)
    if (!news.empty()) tell(get(workId), author + " announced " + labelOf(change.work) + "." + news);
}

void WorkCoordinator::tellTeam(const Work& finished) {
  bool isLastPart = true;
  int parts = 0;
  for (const auto& part : worksOf(finished.project)) {
    if (part.team != finished.team) continue;
    ++parts;
    if (!part.isOpen()) continue;
    isLastPart = false;
    if (part.agent != finished.agent)
      tell(part, "Teammate " + agents_.displayName(finished.agent) + ": " + labelOf(finished) + outcomeOf(finished) + ".");
  }
  if (isLastPart && parts > 1)
    tell(finished, "All parts of \"" + finished.goal + "\" are done. Check once that they work together.");
}

void WorkCoordinator::tellInterested(const BoardChange& change) {
  const auto wasUnblocked = [&](const Work& work) {
    return std::any_of(change.unblocked.begin(), change.unblocked.end(),
                       [&](const auto& other) { return other.id == work.id; });
  };
  const auto owner = agents_.displayName(change.work.agent);
  for (const auto& work : change.interested) {
    if (wasUnblocked(work)) continue;
    const bool isPromised = change.work.isOpen() && !change.work.isOffered();
    const auto news = isPromised ? " will provide it" : outcomeOf(change.work);
    tell(work, "Something you need for " + labelOf(work) + ": " + labelOf(change.work) + (owner.empty() ? "" : " by " + owner) +
                   news + ". Reuse it instead of writing your own.");
  }
}

void WorkCoordinator::persist(const Work& work) {
  context_.store.save(work);
  context_.events.changed(work.project, "work");
}

std::vector<Work> WorkCoordinator::worksOf(const std::string& project) const {
  std::vector<Work> works;
  for (const auto& [boardProject, board] : boards_)
    if (project == kGlobalBus || project == boardProject)
      for (const auto& [id, work] : board.all()) works.push_back(work);
  std::sort(works.begin(), works.end(), [](const auto& a, const auto& b) { return a.createdAt > b.createdAt; });
  return works;
}

std::vector<Work> WorkCoordinator::openWorksOf(const std::string& agent) const {
  std::vector<Work> open;
  for (const auto& work : worksOf(agents_.get(agent).project))
    if (work.agent == agent && work.isOpen()) open.push_back(work);
  return open;
}

std::vector<Work> WorkCoordinator::openTasksOf(const std::string& project) const {
  auto works = worksOf(project);
  std::erase_if(works, [](const auto& work) { return !work.isOffered(); });
  return works;
}

bool WorkCoordinator::isOwnedBy(const std::string& workId, const std::string& agent) const {
  for (const auto& [project, board] : boards_)
    if (const auto found = board.all().find(workId); found != board.all().end())
      return found->second.agent == agent && found->second.isOpen();
  return false;
}

Team WorkCoordinator::teamOf(const std::string& agent) const {
  const auto& project = agents_.get(agent).project;
  for (const auto& mine : worksOf(project)) {
    if (mine.agent != agent || mine.team.empty()) continue;
    Team team{.id = mine.team};
    for (const auto& work : worksOf(project))
      if (work.team == mine.team && work.agent != agent && agents_.isOnline(work.agent)) addMissing(team.members, {work.agent});
    return team;
  }
  throw DomainError("You are not in a team");
}

const Work& WorkCoordinator::get(const std::string& workId) const {
  return const_cast<WorkCoordinator*>(this)->boardHolding(workId).get(workId);
}

bool WorkCoordinator::isOpen(const std::string& workId) const {
  return std::any_of(boards_.begin(), boards_.end(), [&](const auto& entry) {
    const auto found = entry.second.all().find(workId);
    return found != entry.second.all().end() && found->second.isOpen();
  });
}

WorkBoard& WorkCoordinator::boardHolding(const std::string& workId) {
  for (auto& [project, board] : boards_)
    if (board.all().contains(workId)) return board;
  throw DomainError("Unknown work: " + workId);
}

void WorkCoordinator::prune() {
  std::map<std::string, std::size_t> closed;
  for (const auto& work : worksOf(kGlobalBus)) {
    const bool isStaleTask = work.isOffered() && context_.now() - work.updatedAt > kKeepClosedFor;
    if (work.isOpen() && !isStaleTask) continue;
    const bool tooMany = ++closed[work.project] > kKeptClosedPerProject;
    if (!tooMany && context_.now() - work.updatedAt <= kKeepClosedFor) continue;
    boardOf(work.project).remove(work.id);
    context_.store.removeWork(work.id);
  }
}

}
