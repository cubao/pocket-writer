// GPL-3.0. The score and segmentation penalty follow shouzibilu's unigram path.
// Fixed-size sorted rows replace the desktop hash tables and vocabulary trie.
#include "engine.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <iterator>

#include "pinyin_index.h"
#include "utf8.h"

extern "C" const uint8_t writer_pinyin[];

namespace naive_pinyin {
using namespace flash;
namespace {
constexpr auto limit = EngineImpl::kMaxInput;
constexpr auto maxWord = std::size(offsets) + 1;
static_assert(std::size(readings) == std::size(syllables) + 1);

uint16_t syllable(std::string_view s, int scheme) {
  if (scheme >= 0) {
    if (s.size() != 2 || s[0] < 'a' || s[0] > 'z') return 0;
    if (s[1] != ';' && (s[1] < 'a' || s[1] > 'z')) return 0;
    const int second = s[1] == ';' ? 26 : s[1] - 'a';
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

uint16_t read16(const uint8_t* data) {
  return data[0] | (uint16_t(data[1]) << 8);
}

struct Row {
  const uint8_t* ptr;
  uint16_t n, base;

  // The first token is relative to its reading. Its ninth bit shares the
  // high bit of token two, leaving room for the score without an extra byte.
  uint16_t token(size_t i) const {
    if (i) return read16(ptr + 2 * i) & 0x7fff;
    return base + ptr[0] + ((ptr[3] & 0x80) << 1);
  }

  // The first syllable is known from its index. Each token carries both
  // a glyph and a reading: all its homophones occupy a contiguous range.
  int compare(const uint16_t* ids) const {
    for (size_t i = 1; i < n; ++i) {
      auto index = token(i);
      if (index < readings[ids[i]].base) return -1;
      if (index >= readings[ids[i] + 1].base) return 1;
    }
    return 0;
  }
  int score() const { return n == 1 ? read16(ptr + 2) : 4 * ptr[1]; }
  char32_t at(size_t i) const { return read16(n == 1 ? ptr : writer_pinyin + 4 * token(i)); }
  bool matches(std::string_view word) const {
    size_t i = 0;
    return szvim::VisitUtf8(word, [&](char32_t ch) { return i < n && at(i++) == ch; }) && i == n;
  }
  void append(std::string& out) const {
    char32_t word[maxWord];
    for (size_t i = 0; i < n; ++i) word[i] = at(i);
    const size_t start = out.size();
    out.resize(start + 3 * n);  // All stored glyphs are three-byte Han characters.
    szvim::EncodeInto(out.data() + start, {word, n});
  }
};

struct Matches {
  Row row;
  const uint8_t* end;
  const uint16_t* ids;
  explicit operator bool() const { return row.ptr != end && !row.compare(ids); }
  void next() { row.ptr += row.n == 1 ? 4 : 2 * row.n; }
};

Matches find(const uint16_t* ids, size_t n) {
  if (n == 1) {
    auto r = readings[*ids];
    auto ptr = writer_pinyin + 4 * r.base;
    return {{ptr, 1, r.base}, ptr + 4 * r.count, ids};
  }
  const auto& table = offsets[n - 2];
  auto data = writer_pinyin + table[*ids];
  auto end = writer_pinyin + table[*ids + 1];
  const size_t stride = 2 * n;
  const auto base = readings[*ids].base;
  size_t lo = 0, hi = (end - data) / stride;
  while (lo < hi) {
    size_t mid = lo + (hi - lo) / 2;
    if (Row{data + mid * stride, uint16_t(n), base}.compare(ids) < 0)
      lo = mid + 1;
    else
      hi = mid;
  }
  return {{data + lo * stride, uint16_t(n), base}, end, ids};
}

struct Path {
  uint16_t ids[limit]{};
  uint8_t ends[limit]{};
  uint16_t alternate[maxWord]{};
  size_t count{};

  // Learning the alternative 反感 for fangan must not override fang'an.
  // At most eight syllables can be saved as a favorite.
  uint8_t separators(std::string_view raw, size_t start, size_t length) const {
    uint8_t mask = 0;
    for (size_t i = 0; i + 1 < length && i < 8; ++i)
      if (raw[ends[start + i] - 1] == '\'') mask |= 1u << i;
    return mask;
  }

  void describe(EngineImpl::Preedit& result, size_t length) const {
    auto& b = result.boundaries;
    b.clear();
    b.reserve(count + 2);
    b.push_back(0);
    for (size_t i = 0; i < count; ++i) b.push_back(ends[i]);
    if (static_cast<size_t>(b.back()) != length) b.push_back(length);
  }
};

// Prefer complete coverage, then the fewest syllables. Apostrophes force a
// boundary but still allow a word to span the two sides, e.g. xi'an.
Path segment(std::string_view raw, int scheme) {
  if (raw.size() > limit) return {};
  struct Step {
    uint16_t id;
    uint8_t prev, count;
  };
  Step best[limit + 1]{}, other[limit + 1]{};
  auto pairScore = [&](Step step) {
    if (!step.prev) return 0;
    const uint16_t ids[]{best[step.prev].id, step.id};
    auto hits = find(ids, 2);
    return hits ? hits.row.score() : 0;
  };
  size_t last = 0;
  for (size_t i = 0; i < raw.size(); ++i) {
    if (i && !best[i].id) continue;
    if (raw[i] == '\'') {
      best[i + 1] = best[i];
      other[i + 1] = other[i];
      continue;
    }
    const size_t stop = std::min(raw.size(), i + (scheme >= 0 ? 2 : 6));
    for (size_t end = i + (scheme >= 0 ? 2 : 1); end <= stop; ++end) {
      if (raw[end - 1] == '\'') break;
      uint16_t id = syllable(raw.substr(i, end - i), scheme);
      if (!id || (best[end].id && best[end].count < best[i].count + 1)) continue;
      Step next{id, static_cast<uint8_t>(i), static_cast<uint8_t>(best[i].count + 1)};
      // For equal splits prefer the stronger pair (min gan vs ming an).
      // Keep the runner-up for exact words, even when the first split wins.
      other[end] = {};
      if (best[end].count == next.count) {
        if (pairScore(next) < pairScore(best[end])) std::swap(next, best[end]);
        other[end] = best[end];
      }
      best[end] = next;
      last = std::max(last, end);
    }
  }
  Path path;
  path.count = best[last].count;
  while (last) {
    auto step = best[last];
    path.ids[step.count - 1] = step.id;
    path.ends[step.count - 1] = last;
    if (path.count <= maxWord && !path.alternate[0] && other[last].id) {
      std::copy(path.ids + step.count, path.ids + path.count, path.alternate + step.count);
      for (auto alt = other[last]; alt.id; alt = best[alt.prev]) path.alternate[alt.count - 1] = alt.id;
    }
    last = step.prev;
  }
  return path;
}

// Each entry points to a word in flash and a ranked continuation. Only the
// shortlisted paths survive. No candidate strings live inside the lattice.
constexpr size_t beamWidth = 5;
struct Choice {
  int32_t score;
  uint32_t offset : 24;  // The entire X4 app slot is smaller than 16 MiB.
  uint32_t len : 4;
  uint32_t next : 4;
  Row row(uint16_t id) const { return {writer_pinyin + offset, uint16_t(len), readings[id].base}; }
};
static_assert(sizeof(Choice) == 8 && maxWord < 16 && beamWidth < 16);
struct Beam {
  Choice steps[beamWidth]{};

  void offer(Row row, int score, size_t next) {
    size_t i = 0;
    while (i < beamWidth && steps[i].len && steps[i].score >= score) ++i;
    if (i == beamWidth) return;
    for (size_t j = beamWidth - 1; j > i; --j) steps[j] = steps[j - 1];
    steps[i] = {score, uint32_t(row.ptr - writer_pinyin), uint32_t(row.n), uint32_t(next)};
  }
};

// Convert shouzibilu's phrase bonus (20), single-character adjustment (-2)
// and final particle bonus (+3) to Wanxiang's integer scale of 1000 / 18.4.
int wordScore(Row row, bool finalWord) {
  int score = row.score() - 1087;
  if (row.n == 1) {
    score -= 109;
    constexpr std::u32string_view particles = U"啊呀吧呢吗啦嘛哦哇呗咯喽";
    if (finalWord && particles.find(row.at(0)) != particles.npos) score += 163;
  }
  return score;
}

uint32_t read24(const uint8_t* data) {
  return read16(data) | (uint32_t(data[2]) << 16);
}

// Only dictionary glyphs (U+4E00..U+9FFF) enter the model. Zero denotes a
// character outside the compact vocabulary, including rare pronunciations.
uint16_t code(char32_t ch) {
  return read16(writer_pinyin + gramCodes + 2 * (ch - 0x4e00));
}

bool trigram(uint16_t a, uint16_t b, uint16_t c) {
  if (!a || !b || !c) return false;
  const auto index = writer_pinyin + gramIndex + a * 3;
  const auto base = read24(index);
  const uint32_t key = (uint32_t(b) << 12) | c;
  uint32_t lo = 0, hi = (read24(index + 3) - base) / 3;
  while (lo < hi) {
    const auto mid = lo + (hi - lo) / 2;
    const auto value = read24(writer_pinyin + base + mid * 3);
    if (value == key) return true;
    if (value < key)
      lo = mid + 1;
    else
      hi = mid;
  }
  return false;
}

int collocation(Row left, Row right) {
  if (left.n == 1 && right.n == 1) return 0;
  const auto b = code(left.at(left.n - 1)), c = code(right.at(0));
  if (!b || !c) return 0;
  // Give one bonus per word boundary. Most retained scores are 63/8,
  // weighted by 0.25 and converted to the same integer scale as wordScore.
  if ((left.n > 1 && trigram(code(left.at(left.n - 2)), b, c)) ||
      (right.n > 1 && trigram(b, c, code(right.at(1)))))
    return 107;
  return 0;
}

template <typename Add, typename Prefer>
void sentences(const Path& path, bool direct, Add add, Prefer prefer) {
  Beam best[limit]{};
  const auto n = path.count;
  for (size_t i = n; i-- > 0;) {
    for (size_t len = 1; len <= std::min(maxWord, n - i); ++len) {
      const size_t end = i + len;
      auto hits = find(path.ids + i, len);
      if (!hits) continue;
      // A hand-picked word can also occur inside a longer phrase. Bound its
      // boost to 2.5 log units and leave individual characters unmodified.
      size_t age = 0;
      const char* favorite = len > 1 && len < n ? prefer(i, len, age) : nullptr;
      for (size_t rank = 0; rank < (favorite ? EngineImpl::kCandidates : 4) && hits; ++rank, hits.next()) {
        const bool selected = favorite && hits.row.matches(favorite);
        if (rank >= 4 && !selected) continue;
        int score = wordScore(hits.row, end == n && i);
        if (selected) {
          score += 136;
          favorite = nullptr;
        }
        if (end == n) {
          best[i].offer(hits.row, score, 0);
          continue;
        }
        const auto& tail = best[end].steps;
        for (size_t k = 0; k < beamWidth && tail[k].len; ++k) {
          const int bonus = collocation(hits.row, tail[k].row(path.ids[end]));
          best[i].offer(hits.row, score + tail[k].score + bonus, k);
        }
      }
    }
  }
  // Leave room for prefix selection. Exact dictionary matches need at most
  // one composed alternative. Discard unlikely variants of long sentences.
  const auto& first = best[0].steps;
  for (size_t k = 0; k < (direct ? 1 : beamWidth) && first[k].len; ++k) {
    if (first[k].score < first[0].score - 250) break;
    std::string phrase;
    phrase.reserve(3 * n);
    for (size_t i = 0, j = k; i < n;) {
      const auto& step = best[i].steps[j];
      step.row(path.ids[i]).append(phrase);
      i += step.len;
      j = step.next;
    }
    add(std::move(phrase), path.ends[n - 1]);
  }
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
  path.describe(result, input.size());
  return result;
}

void EngineImpl::LearnWord(std::string_view input, std::string_view word) {
  while (!input.empty() && input.back() == '\'') input.remove_suffix(1);
  if (input.empty() || input.size() > 24 || word.empty() || word.size() > 24) return;
  auto path = segment(input, scheme_);
  if (!path.count || path.count > std::size(favorites_[0].ids) || path.ends[path.count - 1] != input.size())
    return;
  auto& item = favorites_[learned_++ % favorites_.size()];
  item.count = path.count;
  item.separators = path.separators(input, 0, path.count);
  std::copy_n(path.ids, path.count, item.ids);
  std::memcpy(item.text, word.data(), word.size());
  item.text[word.size()] = 0;
}

std::vector<MatchCandidate> EngineImpl::Lookup(std::string_view input, Preedit* split) const {
  std::vector<MatchCandidate> out;
  LookupInto(input, out, split);
  return out;
}

void EngineImpl::LookupInto(std::string_view input, std::vector<MatchCandidate>& out, Preedit* split) const {
  out.clear();
  auto path = segment(input, scheme_);
  if (split) path.describe(*split, input.size());
  const auto n = path.count;
  if (!n) return;
  out.reserve(kCandidates);
  auto add = [&](std::string text, size_t consumed) {
    if (out.size() >= kCandidates || text.empty()) return;
    for (const auto& c : out)
      if (c.text == text) return;
    out.push_back({std::move(text), static_cast<int>(consumed)});
  };
  // Whole input shows all recent selections. A subphrase only needs the
  // latest choice so that changing one's mind reverses the previous boost.
  auto preferred = [&](size_t start, size_t length, size_t& age) -> const char* {
    if (!learned_ || length > std::size(favorites_[0].ids)) return nullptr;
    const auto separators = path.separators(input, start, length);
    while (age < std::min(favorites_.size(), learned_)) {
      const auto& f = favorites_[(learned_ - 1 - age) % favorites_.size()];
      ++age;
      if (length == f.count && separators == f.separators &&
          std::equal(f.ids, f.ids + length, path.ids + start))
        return f.text;
    }
    return nullptr;
  };
  size_t age = 0;
  while (const auto* word = preferred(0, n, age)) add(word, path.ends[n - 1]);
  auto choices = [&](size_t length) {
    auto primary = find(path.ids, length);
    Matches alternate{};
    if (length == n && path.alternate[0]) alternate = find(path.alternate, n);
    while ((primary || alternate) && out.size() < kCandidates) {
      auto& hit =
          !alternate || (primary && primary.row.score() >= alternate.row.score()) ? primary : alternate;
      std::string word;
      hit.row.append(word);
      add(std::move(word), path.ends[length - 1]);
      hit.next();
    }
  };
  if (n <= maxWord) choices(n);
  if (n == 1 || out.size() == kCandidates) return;
  sentences(path, !out.empty(), add, preferred);
  for (size_t len = std::min(maxWord, n - 1); len && out.size() < kCandidates; --len) choices(len);
}
}  // namespace naive_pinyin
