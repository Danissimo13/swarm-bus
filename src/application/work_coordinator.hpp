#pragma once

#include "application/agent_registry.hpp"
#include "domain/work_board.hpp"

namespace swarm {

struct WorkDeclaration {
  std::string agent;
  std::string title;
  std::string details;
  std::string goal;
  std::string team;
  Strings paths;
  Strings provides;
  Strings needs;
  bool planned = false;
};

struct SharedWork {
  std::string work;
  std::string partner;
  std::string partnerWork;
  std::string title;
  Strings paths;
};

struct Team {
  std::string id;
  Strings members;
};

class WorkCoordinator {
 public:
  static constexpr Millis kKeepClosedFor = 7 * kDay;
  static constexpr std::size_t kKeptClosedPerProject = 100;

  WorkCoordinator(BusContext& context, AgentRegistry& agents, MessageCenter& messages)
      : context_(context), agents_(agents), messages_(messages) {}

  void restore(std::vector<Work> works);

  BoardChange announce(const WorkDeclaration& declaration);
  BoardChange update(const std::string& agent, const std::string& workId, const WorkRevision& revision);
  Work offerNew(const std::string& project, const WorkDeclaration& declaration);
  Work handOff(const std::string& agent, const std::string& workId, const std::string& details, const std::string& to);
  BoardChange take(const std::string& agent, const std::string& workId);
  Work share(const SharedWork& shared);
  std::optional<Work> claimForEdit(const std::string& agent, const std::string& path);

  void startByUser(const std::string& workId);
  void abandonByUser(const std::string& workId);
  void finishImplicitWork(const std::string& agent);
  void abandonAllOf(const std::string& agent);

  std::vector<Work> openWorksOf(const std::string& agent) const;
  std::vector<Work> openTasksOf(const std::string& project) const;
  bool isOwnedBy(const std::string& workId, const std::string& agent) const;
  Team teamOf(const std::string& agent) const;
  std::vector<Work> worksOf(const std::string& project) const;
  const Work& get(const std::string& workId) const;
  bool isOpen(const std::string& workId) const;
  void prune();

 private:
  WorkBoard& boardOf(const std::string& project) { return boards_[project]; }
  WorkBoard& boardHolding(const std::string& workId);
  std::string newWorkId() { return "w" + std::to_string(context_.nextSequence()); }
  Work draft(const std::string& project, const WorkDeclaration& declaration);
  BoardChange revise(const std::string& workId, const WorkRevision& revision);
  void close(const Work& work, WorkStatus status);
  void publish(const BoardChange& change);
  void persist(const Work& work);
  void tell(const Work& work, const std::string& text, Urgency urgency = Urgency::Normal);
  void tellInterested(const BoardChange& change);
  void tellOwnersOfRelated(const BoardChange& change);
  void tellTeam(const Work& finished);

  BusContext& context_;
  AgentRegistry& agents_;
  MessageCenter& messages_;
  std::map<std::string, WorkBoard> boards_;
};

}
