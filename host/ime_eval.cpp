// Offline checks on public full-pinyin TSVs. Never print input or target text.
#include <algorithm>
#include <charconv>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "engine.h"
#include "pinyin_index.h"

namespace {
using Engine = naive_pinyin::EngineImpl;
using Codes = std::map<std::string_view, std::string>;

Codes doublePinyin(std::string_view name) {
  constexpr std::string_view alphabet = "abcdefghijklmnopqrstuvwxyz;";
  Codes result;
  for (const auto& scheme : naive_pinyin::flash::schemes) {
    if (scheme.name != name) continue;
    for (size_t i = 0; i < std::size(scheme.ids); ++i) {
      const auto id = scheme.ids[i];
      if (id) result[naive_pinyin::flash::syllables[id]] = {alphabet[i / 27], alphabet[i % 27]};
    }
  }
  return result;
}

// Only convert a case with one possible partition into the annotated number
// of syllables. Neither the target text nor the tested ranker chooses a split.
std::string convert(std::string_view input, size_t count, const Codes& codes) {
  if (input.size() > 6 * count || input.size() < count) return {};
  struct Route {
    std::string keys;
    unsigned ways = 0;
  };
  std::vector<Route> current(input.size() + 1);
  current.front().ways = 1;
  for (size_t part = 0; part < count; ++part) {
    std::vector<Route> next(current.size());
    for (size_t i = 0; i < input.size(); ++i) {
      if (!current[i].ways) continue;
      for (size_t len = 1; len <= 6 && i + len <= input.size(); ++len) {
        const auto it = codes.find(input.substr(i, len));
        if (it == codes.end()) continue;
        auto& dest = next[i + len];
        dest.ways = std::min(2u, dest.ways + current[i].ways);
        if (dest.ways == 1) dest.keys = current[i].keys + it->second;
      }
    }
    current.swap(next);
  }
  return current.back().ways == 1 ? current.back().keys : "";
}

std::vector<std::string_view> fields(std::string_view line) {
  std::vector<std::string_view> result;
  for (;;) {
    const auto tab = line.find('\t');
    result.push_back(line.substr(0, tab));
    if (tab == line.npos) return result;
    line.remove_prefix(tab + 1);
  }
}

bool evaluate(const Engine& engine, const Codes& codes, const char* name) {
  std::ifstream file(name);
  size_t total = 0, skipped = 0, tooLong = 0, first = 0, five = 0, nine = 0;
  size_t input = 0, gold = 0, syllables = 0;
  bool header = true;
  for (std::string line; std::getline(file, line);) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.empty() || line[0] == '#') continue;
    const auto row = fields(line);
    if (header) {
      auto column = [&](std::string_view label) {
        return size_t(std::find(row.begin(), row.end(), label) - row.begin());
      };
      input = column("input");
      gold = column("gold");
      if (!codes.empty()) syllables = column("syllables");
      if (std::max({input, gold, syllables}) >= row.size()) return false;
      header = false;
      continue;
    }
    if (std::max({input, gold, syllables}) >= row.size() || row[input].empty() || row[gold].empty())
      return false;
    std::string keys(row[input]);
    if (!codes.empty()) {
      const auto field = row[syllables];
      size_t count = 0;
      const auto end = field.data() + field.size();
      auto parsed = std::from_chars(field.data(), end, count);
      if (parsed.ec != std::errc{} || parsed.ptr != end || !count) return false;
      if (count > Engine::kMaxInput / 2) {
        ++total;
        ++tooLong;
        continue;
      }
      keys = convert(keys, count, codes);
      if (keys.empty()) {
        ++skipped;
        continue;
      }
    }
    ++total;
    if (keys.size() > Engine::kMaxInput) {
      ++tooLong;
      continue;
    }
    const auto words = engine.Lookup(keys);
    for (size_t i = 0; i < words.size() && i < 9; ++i) {
      if (words[i].consumed != int(keys.size()) || words[i].text != row[gold]) continue;
      first += i == 0;
      five += i < 5;
      ++nine;
      break;
    }
  }
  if (!file.eof() || !total) return false;
  std::cout << "n=" << total << " skipped=" << skipped << " too-long=" << tooLong
            << " top1=" << 100.0 * first / total << "% top5=" << 100.0 * five / total
            << "% top9=" << 100.0 * nine / total << "%\n";
  return true;
}
}  // namespace

int main(int argc, char** argv) {
  Engine engine;
  if (argc < 3 || !engine.setScheme(argv[1])) {
    std::cerr << "Usage: ime_eval <full|ziranma|...> <full-pinyin.tsv> [...]\n";
    return 2;
  }
  const auto codes = doublePinyin(argv[1]);
  std::cout << std::fixed << std::setprecision(2);
  for (int i = 2; i < argc; ++i) {
    if (!evaluate(engine, codes, argv[i])) {
      std::cerr << "Cannot evaluate table " << (i - 1) << ". Check path, columns and rows.\n";
      return 1;
    }
  }
}
