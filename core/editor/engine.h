// Pocket Writer's bounded, flash-backed implementation of szvim's typed IME.
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace naive_pinyin {
struct MatchCandidate {
  std::string text;
  int consumed;
};

class EngineImpl {
 public:
  static constexpr size_t kMaxInput = 48;
  static constexpr size_t kCandidates = 45;
  struct Preedit {
    std::vector<int> boundaries;
  };
  bool setScheme(std::string_view name);
  const char* scheme() const;
  bool CanTypeSemicolon(const std::string& raw, size_t caret) const;
  Preedit Split(std::string_view input) const;
  // Reuse the active preedit's candidate storage on every keystroke.
  void LookupInto(std::string_view input, std::vector<MatchCandidate>& out, Preedit* split = nullptr) const;
  std::vector<MatchCandidate> Lookup(std::string_view input, Preedit* split = nullptr) const;
  void LearnWord(std::string_view input, std::string_view word);
  size_t learned() const { return learned_; }

 private:
  // Session-local preferences only. Never write the user's keystrokes to NVS.
  struct Favorite {
    uint16_t ids[8]{};
    uint8_t count{}, separators{};
    char text[25]{};
  };
  std::array<Favorite, 16> favorites_{};
  size_t learned_ = 0;
  int scheme_ = -1;
};
}  // namespace naive_pinyin
