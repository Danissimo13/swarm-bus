#pragma once

#include <filesystem>
#include <memory>

#include "application/ports.hpp"

struct sqlite3;

namespace swarm {

class SqliteStore : public BusStore {
 public:
  explicit SqliteStore(const std::filesystem::path& file);

  StoredState load() override;
  void save(const Project& project) override;
  void save(const AgentState& agent) override;
  void save(const Work& work) override;
  void save(const Message& message) override;
  void save(const Job& job) override;
  void save(const Proposal& proposal) override;
  void save(const Note& note) override;
  void save(const FollowUp& followUp) override;
  void saveSequence(Sequence last) override;
  void removeProject(const std::string& id) override;
  void removeAgent(const std::string& id) override;
  void removeWork(const std::string& id) override;
  void removeMessage(Sequence id) override;
  void removeJob(const std::string& id) override;
  void removeProposal(const std::string& id) override;
  void removeNote(const std::string& id) override;
  void removeFollowUp(const std::string& id) override;

 private:
  struct Closer {
    void operator()(sqlite3* database) const;
  };

  void execute(const std::string& sql);
  void put(const std::string& kind, const std::string& id, const std::string& body);
  void remove(const std::string& kind, const std::string& id);

  std::unique_ptr<sqlite3, Closer> database_;
};

}
