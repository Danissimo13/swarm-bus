#include "infrastructure/sqlite_store.hpp"

#include <sqlite3.h>

#include "infrastructure/serialization.hpp"

namespace swarm {
namespace {

constexpr auto kProject = "project";
constexpr auto kAgent = "agent";
constexpr auto kWork = "work";
constexpr auto kMessage = "message";
constexpr auto kJob = "job";
constexpr auto kProposal = "proposal";
constexpr auto kNote = "note";
constexpr auto kFollowUp = "follow_up";
constexpr auto kSequence = "sequence";

class Statement {
 public:
  Statement(sqlite3* database, const std::string& sql) : database_(database) {
    if (sqlite3_prepare_v2(database, sql.c_str(), -1, &handle_, nullptr) != SQLITE_OK) fail();
  }
  ~Statement() { sqlite3_finalize(handle_); }
  Statement(const Statement&) = delete;
  Statement& operator=(const Statement&) = delete;

  Statement& bind(int index, const std::string& value) {
    sqlite3_bind_text(handle_, index, value.data(), static_cast<int>(value.size()), SQLITE_TRANSIENT);
    return *this;
  }

  bool step() {
    const int code = sqlite3_step(handle_);
    if (code != SQLITE_ROW && code != SQLITE_DONE) fail();
    return code == SQLITE_ROW;
  }

  std::string text(int column) const {
    const auto* data = reinterpret_cast<const char*>(sqlite3_column_text(handle_, column));
    return data ? std::string(data, static_cast<std::size_t>(sqlite3_column_bytes(handle_, column))) : std::string();
  }

 private:
  [[noreturn]] void fail() const { throw std::runtime_error(std::string("SQLite: ") + sqlite3_errmsg(database_)); }

  sqlite3* database_;
  sqlite3_stmt* handle_ = nullptr;
};

}

void SqliteStore::Closer::operator()(sqlite3* database) const { sqlite3_close(database); }

SqliteStore::SqliteStore(const std::filesystem::path& file) {
  sqlite3* database = nullptr;
  const auto utf8 = file.u8string();
  const int code = sqlite3_open(reinterpret_cast<const char*>(utf8.c_str()), &database);
  database_.reset(database);
  if (code != SQLITE_OK) throw std::runtime_error("Cannot open " + file.string());
  execute("PRAGMA journal_mode=WAL");
  execute("PRAGMA synchronous=NORMAL");
  execute("CREATE TABLE IF NOT EXISTS entity (kind TEXT, id TEXT, body TEXT NOT NULL, PRIMARY KEY (kind, id)) WITHOUT ROWID");
}

StoredState SqliteStore::load() {
  StoredState state;
  Statement rows(database_.get(), "SELECT kind, body FROM entity");
  while (rows.step()) {
    const auto kind = rows.text(0);
    const auto body = Json::parse(rows.text(1));
    if (kind == kProject) state.projects.push_back(body.get<Project>());
    if (kind == kAgent) state.agents.push_back(body.get<AgentState>());
    if (kind == kWork) state.works.push_back(body.get<Work>());
    if (kind == kMessage) state.messages.push_back(body.get<Message>());
    if (kind == kJob) state.jobs.push_back(body.get<Job>());
    if (kind == kProposal) state.proposals.push_back(body.get<Proposal>());
    if (kind == kNote) state.notes.push_back(body.get<Note>());
    if (kind == kFollowUp) state.followUps.push_back(body.get<FollowUp>());
    if (kind == kSequence) state.lastSequence = body.get<Sequence>();
  }
  return state;
}

void SqliteStore::save(const Project& project) { put(kProject, project.id, toText(project)); }
void SqliteStore::save(const AgentState& agent) { put(kAgent, agent.id, toText(agent)); }
void SqliteStore::save(const Work& work) { put(kWork, work.id, toText(work)); }
void SqliteStore::save(const Message& message) { put(kMessage, std::to_string(message.id), toText(message)); }
void SqliteStore::save(const Job& job) { put(kJob, job.id, toText(job)); }
void SqliteStore::save(const Proposal& proposal) { put(kProposal, proposal.id, toText(proposal)); }
void SqliteStore::save(const Note& note) { put(kNote, note.id, toText(note)); }
void SqliteStore::save(const FollowUp& followUp) { put(kFollowUp, followUp.id, toText(followUp)); }
void SqliteStore::saveSequence(Sequence last) { put(kSequence, "last", std::to_string(last)); }
void SqliteStore::removeProject(const std::string& id) { remove(kProject, id); }
void SqliteStore::removeAgent(const std::string& id) { remove(kAgent, id); }
void SqliteStore::removeWork(const std::string& id) { remove(kWork, id); }
void SqliteStore::removeMessage(Sequence id) { remove(kMessage, std::to_string(id)); }
void SqliteStore::removeJob(const std::string& id) { remove(kJob, id); }
void SqliteStore::removeProposal(const std::string& id) { remove(kProposal, id); }
void SqliteStore::removeNote(const std::string& id) { remove(kNote, id); }
void SqliteStore::removeFollowUp(const std::string& id) { remove(kFollowUp, id); }

void SqliteStore::execute(const std::string& sql) { Statement(database_.get(), sql).step(); }

void SqliteStore::put(const std::string& kind, const std::string& id, const std::string& body) {
  Statement(database_.get(), "INSERT OR REPLACE INTO entity (kind, id, body) VALUES (?, ?, ?)")
      .bind(1, kind)
      .bind(2, id)
      .bind(3, body)
      .step();
}

void SqliteStore::remove(const std::string& kind, const std::string& id) {
  Statement(database_.get(), "DELETE FROM entity WHERE kind = ? AND id = ?").bind(1, kind).bind(2, id).step();
}

}
