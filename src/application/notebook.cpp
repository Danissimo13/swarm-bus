#include "application/notebook.hpp"

#include <algorithm>

namespace swarm {

void Notebook::restore(std::vector<Note> notes) {
  for (auto& note : notes) notes_.emplace(note.id, note);
}

Note Notebook::write(const std::string& project, const std::string& agent, const std::string& topic,
                     const std::string& text) {
  const auto existing = std::find_if(notes_.begin(), notes_.end(), [&](const auto& entry) {
    return entry.second.project == project && entry.second.topic == topic;
  });
  Note note{.project = project, .topic = topic, .text = text, .agent = agent, .at = context_.now()};
  note.validate();
  note.id = existing != notes_.end() ? existing->first : "n" + std::to_string(context_.nextSequence());
  notes_.insert_or_assign(note.id, note);
  context_.store.save(note);
  dropOldest(project);
  messages_.post({.bus = project,
                  .kind = agent.empty() ? MessageKind::User : MessageKind::Agent,
                  .from = agent,
                  .text = "Shared note, " + topic + ": " + text});
  return note;
}

void Notebook::erase(const std::string& id) {
  const auto found = notes_.find(id);
  if (found == notes_.end()) throw DomainError("Unknown note: " + id);
  const auto project = found->second.project;
  notes_.erase(found);
  context_.store.removeNote(id);
  context_.events.changed(project, "note");
}

std::vector<Note> Notebook::notesOf(const std::string& project) const {
  std::vector<Note> notes;
  for (const auto& [id, note] : notes_)
    if (project == kGlobalBus || note.project == project) notes.push_back(note);
  std::sort(notes.begin(), notes.end(), [](const auto& a, const auto& b) { return a.at > b.at; });
  return notes;
}

void Notebook::dropOldest(const std::string& project) {
  const auto notes = notesOf(project);
  for (std::size_t i = kKeptPerProject; i < notes.size(); ++i) erase(notes[i].id);
}

}
