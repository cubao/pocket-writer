// GPL-3.0. The score and segmentation penalty follow shouzibilu's unigram path.
// Fixed-size sorted rows replace the desktop hash tables and vocabulary trie.
#include "engine.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <iterator>

#include "utf8.h"

extern "C" const uint8_t writer_pinyin[];

namespace naive_pinyin {
namespace {
struct Reading {
  uint16_t base, count;
};
struct Scheme {
  const char* name;
  uint16_t ids[26 * 27];
};
#include "../../assets/pinyin.inc"

constexpr auto limit = EngineImpl::kMaxInput;
constexpr auto maxWord = std::size(offsets) + 1;
static_assert(std::size(readings) == std::size(syllables) + 1);

uint16_t syllable(std::string_view s, int scheme) {
  if (scheme >= 0) {
    if (s.size() != 2 || s[0] < 'a' || s[0] > 'z') return 0;
    int second = s[1] == ';' ? 26 : s[1] - 'a';
    if (second < 0 || second >= 27) return 0;
    return schemes[scheme].ids[(s[0] - 'a') * 27 + second];
  }
  // Match the full-pinyin spellings accepted by shouzibilu's syllable.cc.
  if (s == "lue") s = "lve";
  if (s == "nue") s = "nve";
  char umlaut[2];
  if (s.size() == 2 && s[1] == 'v' && std::string_view("jqxy").find(s[0]) != std::string_view::npos) {
    umlaut[0] = s[0];
    umlaut[1] = 'u';
    s = {umlaut, 2};
  }
  auto it = std::lower_bound(std::begin(syllables) + 1, std::end(syllables), s);
  if (it == std::end(syllables) || s != *it) return 0;
  return it - std::begin(syllables);
}

struct Path {
  uint16_t ids[limit]{};
  uint8_t ends[limit]{};
  size_t count{};
};

// Prefer complete coverage, then the fewest syllables. Apostrophes force a
// boundary but still allow a word to span the two sides, e.g. xi'an.
Path segment(std::string_view raw, int scheme) {
  struct Step {
    uint16_t id;
    uint8_t prev, count;
  };
  Step best[limit + 1]{};
  if (raw.size() > limit) return {};
  size_t last = 0;
  for (size_t i = 0; i < raw.size(); ++i) {
    if (i && !best[i].id) continue;
    if (raw[i] == '\'') {
      best[i + 1] = best[i];
      continue;
    }
    for (size_t end = i + 1; end <= std::min(raw.size(), i + (scheme >= 0 ? 2 : 6)); ++end) {
      if (raw[end - 1] == '\'') break;
      uint16_t id = syllable(raw.substr(i, end - i), scheme);
      if (!id || (best[end].id && best[end].count < best[i].count + 1)) continue;
      best[end] = {id, static_cast<uint8_t>(i), static_cast<uint8_t>(best[i].count + 1)};
      last = std::max(last, end);
    }
  }
  Path path;
  path.count = best[last].count;
  while (last) {
    auto step = best[last];
    path.ids[step.count - 1] = step.id;
    path.ends[step.count - 1] = last;
    last = step.prev;
  }
  return path;
}

uint16_t read16(const uint8_t* data) {
  return data[0] | (uint16_t(data[1]) << 8);
}

struct Row {
  const uint8_t* ptr;
  size_t n;

  // The first syllable is known from its index. Each token carries both
  // a glyph and a reading: all its homophones occupy a contiguous range.
  int compare(const uint16_t* ids) const {
    for (size_t i = 1; i < n; ++i) {
      auto token = read16(ptr + 2 * i);
      if (token < readings[ids[i]].base) return -1;
      if (token >= readings[ids[i] + 1].base) return 1;
    }
    return 0;
  }
  int score() const { return n == 1 ? read16(ptr + 2) : 4 * ptr[2 * n]; }
  char32_t at(size_t i) const {
    return read16(n == 1 ? ptr : writer_pinyin + 4 * read16(ptr + 2 * i));
  }
  void append(std::string& out) const {
    char32_t word[maxWord];
    for (size_t i = 0; i < n; ++i) word[i] = at(i);
    out += szvim::Encode({word, n});
  }
};

struct Matches {
  Row row;
  const uint8_t* end;
  const uint16_t* ids;
  explicit operator bool() const { return row.ptr < end && !row.compare(ids); }
  void next() { row.ptr += row.n == 1 ? 4 : 2 * row.n + 1; }
};

Matches find(const uint16_t* ids, size_t n) {
  if (n == 1) {
    auto r = readings[*ids];
    auto ptr = writer_pinyin + 4 * r.base;
    return {{ptr, 1}, ptr + 4 * r.count, ids};
  }
  const auto& table = offsets[n - 2];
  auto data = writer_pinyin + table[*ids];
  auto end = writer_pinyin + table[*ids + 1];
  const size_t stride = 2 * n + 1;
  size_t lo = 0, hi = (end - data) / stride;
  while (lo < hi) {
    size_t mid = lo + (hi - lo) / 2;
    if (Row{data + mid * stride, n}.compare(ids) < 0)
      lo = mid + 1;
    else
      hi = mid;
  }
  return {{data + lo * stride, n}, end, ids};
}
}  // namespace

bool EngineImpl::setScheme(std::string_view name) {
  int chosen = -1;
  if (name != "full") {
    for (size_t i = 0; i < std::size(schemes); ++i)
      if (name == schemes[i].name) chosen = static_cast<int>(i);
    if (chosen == -1) return false;
  }
  if (chosen != scheme_) learned_ = 0;
  scheme_ = chosen;
  return true;
}

const char* EngineImpl::scheme() const {
  return scheme_ < 0 ? "full" : schemes[scheme_].name;
}

bool EngineImpl::CanTypeSemicolon(const std::string& raw, size_t caret) const {
  if (scheme_ < 0 || !caret || caret > raw.size()) return false;
  const size_t start = raw.rfind('\'', caret - 1) + 1;
  const char code[]{raw[caret - 1], ';'};
  return (caret - start) % 2 && syllable({code, 2}, scheme_);
}

EngineImpl::Preedit EngineImpl::Split(std::string_view input) const {
  auto path = segment(input, scheme_);
  Preedit result;
  auto& b = result.boundaries;
  b.reserve(path.count + 2);
  b.push_back(0);
  for (size_t i = 0; i < path.count; ++i) b.push_back(path.ends[i]);
  if (static_cast<size_t>(b.back()) != input.size()) b.push_back(input.size());
  return result;
}

void EngineImpl::LearnWord(std::string_view input, std::string_view word) {
  if (input.empty() || input.size() > 24 || word.empty() || word.size() > 24) return;
  auto path = segment(input, scheme_);
  if (!path.count || path.count > std::size(favorites_[0].ids) || path.ends[path.count - 1] != input.size())
    return;
  auto& item = favorites_[learned_++ % favorites_.size()];
  item.count = path.count;
  std::copy_n(path.ids, path.count, item.ids);
  std::memcpy(item.text, word.data(), word.size());
  item.text[word.size()] = 0;
}

std::vector<MatchCandidate> EngineImpl::Lookup(std::string_view input) const {
  auto path = segment(input, scheme_);
  const auto n = path.count;
  if (!n) return {};
  std::vector<MatchCandidate> out;
  out.reserve(kCandidates);
  auto add = [&](std::string text, size_t consumed) {
    if (out.size() >= kCandidates || text.empty()) return;
    for (const auto& c : out)
      if (c.text == text) return;
    out.push_back({std::move(text), static_cast<int>(consumed)});
  };
  for (size_t i = 0; i < std::min(favorites_.size(), learned_); ++i) {
    auto& f = favorites_[(learned_ - 1 - i) % favorites_.size()];
    if (n == f.count && std::equal(path.ids, path.ids + n, f.ids)) add(f.text, path.ends[n - 1]);
  }
  auto choices = [&](size_t length) {
    for (auto hits = find(path.ids, length); hits && out.size() < kCandidates; hits.next()) {
      std::string word;
      hits.row.append(word);
      add(std::move(word), path.ends[length - 1]);
    }
  };
  if (n <= maxWord) choices(n);
  if (n == 1) return out;

  // Best suffix per syllable. Keep row pointers into flash, never a copy of the
  // full lattice. The generator guarantees a single for every reading.
  int score[limit + 1]{};
  Row best[limit]{};
  for (size_t i = n; i-- > 0;) {
    score[i] = -1000000;
    for (size_t len = 1; len <= std::min(maxWord, n - i); ++len) {
      auto hits = find(path.ids + i, len);
      if (!hits) continue;
      int total = hits.row.score() - 1100 + score[i + len];
      if (total > score[i]) {
        score[i] = total;
        best[i] = hits.row;
      }
    }
  }
  if (best[0].ptr) {
    std::string phrase;
    for (size_t i = 0; i < n; i += best[i].n) best[i].append(phrase);
    add(std::move(phrase), path.ends[n - 1]);
  }
  for (size_t len = std::min(maxWord, n - 1); len > 0; --len) choices(len);
  return out;
}
}  // namespace naive_pinyin
