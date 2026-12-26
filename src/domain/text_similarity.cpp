#include "domain/text_similarity.hpp"

#include <algorithm>
#include <cctype>
#include <set>

namespace swarm {
namespace {

using Words = std::set<std::string>;

const Words kNoise{"a", "an", "and", "the", "to", "of", "in", "for", "on", "with", "add", "make", "create", "implement",
                   "new", "update", "fix", "function", "helper", "class", "module", "code"};

constexpr std::size_t kShortestPlural = 3;

bool isWordByte(unsigned char c) { return std::isalnum(c) || c >= 0x80; }

Words wordsOf(const std::string& text) {
  Words words;
  std::string word;
  bool previousLower = false;
  const auto flush = [&] {
    if (word.size() > kShortestPlural && word.ends_with('s')) word.pop_back();
    if (!word.empty()) words.insert(word);
    word.clear();
  };
  for (const unsigned char c : text) {
    if (!isWordByte(c) || (std::isupper(c) && previousLower)) flush();
    if (isWordByte(c)) word.push_back(static_cast<char>(c < 0x80 ? std::tolower(c) : c));
    previousLower = std::islower(c) != 0;
  }
  flush();
  return words;
}

Words meaningfulWordsOf(const std::string& text) {
  auto words = wordsOf(text);
  std::erase_if(words, [](const auto& word) { return kNoise.contains(word); });
  return words;
}

}

double similarity(const std::string& a, const std::string& b) {
  const auto left = meaningfulWordsOf(a);
  const auto right = meaningfulWordsOf(b);
  if (left.empty() || right.empty()) return 0;
  const auto common = std::count_if(left.begin(), left.end(), [&](const auto& word) { return right.contains(word); });
  return static_cast<double>(common) / static_cast<double>(left.size() + right.size() - common);
}

bool namesSameThing(const std::string& a, const std::string& b) {
  return wordsOf(a) == wordsOf(b) || similarity(a, b) >= 0.6;
}

}
