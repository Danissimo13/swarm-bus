#pragma once

#include "domain/agent.hpp"
#include "domain/follow_up.hpp"
#include "domain/job_queue.hpp"
#include "domain/machine.hpp"
#include "domain/message.hpp"
#include "domain/note.hpp"
#include "domain/project.hpp"
#include "domain/proposal.hpp"
#include "domain/work_board.hpp"

namespace swarm {

struct StoredState {
  std::vector<Project> projects;
  std::vector<AgentState> agents;
  std::vector<Work> works;
  std::vector<Message> messages;
  std::vector<Job> jobs;
  std::vector<Proposal> proposals;
  std::vector<Note> notes;
  std::vector<FollowUp> followUps;
  Sequence lastSequence = 0;
};

class BusStore {
 public:
  virtual ~BusStore() = default;
  virtual StoredState load() = 0;
  virtual void save(const Project& project) = 0;
  virtual void save(const AgentState& agent) = 0;
  virtual void save(const Work& work) = 0;
  virtual void save(const Message& message) = 0;
  virtual void save(const Job& job) = 0;
  virtual void save(const Proposal& proposal) = 0;
  virtual void save(const Note& note) = 0;
  virtual void save(const FollowUp& followUp) = 0;
  virtual void saveSequence(Sequence last) = 0;
  virtual void removeProject(const std::string& id) = 0;
  virtual void removeAgent(const std::string& id) = 0;
  virtual void removeWork(const std::string& id) = 0;
  virtual void removeMessage(Sequence id) = 0;
  virtual void removeJob(const std::string& id) = 0;
  virtual void removeProposal(const std::string& id) = 0;
  virtual void removeNote(const std::string& id) = 0;
  virtual void removeFollowUp(const std::string& id) = 0;
};

class EventPublisher {
 public:
  virtual ~EventPublisher() = default;
  virtual void changed(const std::string& bus, const std::string& topic) = 0;
};

class Clock {
 public:
  virtual ~Clock() = default;
  virtual Millis now() const = 0;
};

class LoadProbe {
 public:
  virtual ~LoadProbe() = default;
  virtual MachineLoad measure() = 0;
};

class LimitsStore {
 public:
  virtual ~LimitsStore() = default;
  virtual void save(const MachineLimits& limits) = 0;
};

}
