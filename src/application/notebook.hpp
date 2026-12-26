#pragma once

#include "application/message_center.hpp"
#include "domain/note.hpp"

namespace swarm {

class Notebook {
 public:
  static constexpr std::size_t kKeptPerProject = 40;

  Notebook(BusContext& context, MessageCenter& messages) : context_(context), messages_(messages) {}

  void restore(std::vector<Note> notes);
  Note write(const std::string& project, const std::string& agent, const std::string& topic, const std::string& text);
  void erase(const std::string& id);
  std::vector<Note> notesOf(const std::string& project) const;

 private:
  void dropOldest(const std::string& project);

  BusContext& context_;
  MessageCenter& messages_;
  std::map<std::string, Note> notes_;
};

}
