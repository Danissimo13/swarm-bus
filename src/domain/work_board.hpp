#pragma once

#include <map>
#include <optional>

#include "domain/common.hpp"

namespace swarm {

enum class WorkStatus { Planned, Active, Blocked, Offered, Done, Abandoned };

struct Work {
  std::string id;
  std::string project;
  std::string agent;
  std::string offeredBy;
  std::string title;
  std::string details;
  std::string goal;
  std::string team;
  Strings paths;
  Strings handedOver;
  Strings provides;
  Strings needs;
  Strings blockedBy;
  std::string result;
  WorkStatus status = WorkStatus::Active;
  bool implicit = false;
  Millis createdAt = 0;
  Millis updatedAt = 0;

  bool isOpen() const { return status != WorkStatus::Done && status != WorkStatus::Abandoned; }
  bool holdsPaths() const { return status == WorkStatus::Active || status == WorkStatus::Blocked; }
  bool isOffered() const { return status == WorkStatus::Offered; }
  bool covers(const std::string& path) const;
  std::string overlapWith(const Work& other) const;
};

enum class RelationKind { PathOverlap, Duplicate, Dependency, Reusable, SharedGoal, OpenTask, Similar };

struct Relation {
  RelationKind kind;
  std::string work;
  std::string agent;
  std::string title;
  std::string subject;
  std::string result;
  bool blocking = false;
};

struct WorkRevision {
  std::optional<WorkStatus> status;
  std::optional<std::string> title;
  std::optional<std::string> details;
  std::optional<std::string> result;
  std::optional<std::string> goal;
  std::optional<std::string> team;
  std::optional<Strings> paths;
  std::optional<Strings> handedOver;
  std::optional<Strings> provides;
  std::optional<Strings> needs;
};

struct BoardChange {
  Work work;
  std::vector<Relation> relations;
  std::vector<Work> unblocked;
  std::vector<Work> stillBlocked;
  std::vector<Work> interested;
  bool statusChanged = false;
};

class WorkBoard {
 public:
  void restore(Work work);
  void remove(const std::string& id) { works_.erase(id); }

  BoardChange declare(Work work);
  BoardChange revise(const std::string& id, const WorkRevision& revision, Millis now);
  BoardChange offer(const std::string& id, Millis now);
  BoardChange assign(const std::string& id, const std::string& agent, Millis now);
  BoardChange forceStart(const std::string& id, Millis now);
  Work extendClaim(const std::string& id, const std::string& path, Millis now);

  const Work& get(const std::string& id) const;
  const std::map<std::string, Work>& all() const { return works_; }
  std::vector<Work> openWorksOf(const std::string& agent) const;
  std::optional<Work> obstacleFor(const std::string& agent, const std::string& path) const;
  const Work* activeWorkCovering(const std::string& agent, const std::string& path) const;

 private:
  Work& mutableWork(const std::string& id);
  std::vector<Relation> relationsOf(const Work& work) const;
  std::vector<Relation> relationsBetween(const Work& work, const Work& other) const;
  bool isStillBlocking(const Work& blocker, const Work& waiting) const;
  void applyBlockers(Work& work, const std::vector<Relation>& relations);
  void releaseWaitingFor(const std::string& id, Millis now, BoardChange& change);
  std::vector<Work> interestedIn(const Work& work) const;
  bool waitsFor(const std::string& waiting, const std::string& target) const;

  std::map<std::string, Work> works_;
};

}
