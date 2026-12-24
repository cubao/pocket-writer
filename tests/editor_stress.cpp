// Deterministic state-machine stress. No device or external input required.
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "layout.h"
#include "storage.h"

using namespace szvim;

namespace {
constexpr const char* keys[] = {
    "i",      "a",      "I",      "A",         "o",         "O",          "c",       "C",         "d",
    "D",      "y",      "Y",      "p",         "P",         "v",          "V",       "Ctrl+V",    "g",
    "G",      "$",      "0",      "^",         "b",         "w",          "e",       "u",         "R",
    "r",      "f",      "t",      "F",         "T",         "n",          "N",       "s",         "S",
    "/",      "?",      "*",      "J",         "x",         "X",          "j",       "k",         "h",
    "l",      "<",      ">",      ".",         "%",         "(",          ")",       "[",         "]",
    "{",      "}",      ":",      ";",         "\\",        "'",          "\"",      "-",         "~",
    "!",      "，",     "你",     "好",        "𠮷",        "1",          "2",       "3",         "4",
    "5",      ",",      ".",      " ",         "a",         "n",          "i",       "h",         "a",
    "o",      "Shift",  "F2",     "Control",   "ArrowLeft", "ArrowRight", "ArrowUp", "ArrowDown", "Home",
    "End",    "Tab",    "Delete", "Backspace", "Enter",     "Escape",     "Escape",  "Escape",    "Escape",
    "Escape", "Escape", "Escape", "Escape",    "PageUp",    "PageDown"};
struct Prng {
  uint32_t seed;
  size_t next(size_t n) {
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return seed % n;
  }
};

void run(unsigned seed, size_t steps) {
  Prng random{seed};
  Engine engine;
  Text initial = U"Alpha，测试 1 (two).\n\t“春天”𠮷\n\nxx\n123\n\t";
  if (seed % 4 == 0) {
    initial.reserve(Editor::kMaxText);
    constexpr View cells = U"\t中文a\n";
    while (initial.size() < Editor::kMaxText) initial += cells[random.next(cells.size())];
  }
  Editor e(std::move(initial), seed % 2);
  std::array<const char*, 96> recent{};
  writer::Buffer bytes;
  for (size_t step = 0; step < steps; ++step) {
    const char* key = keys[random.next(std::size(keys))];
    recent[step % recent.size()] = key;
    if ((!std::strcmp(key, "PageDown") || !std::strcmp(key, "PageUp")) &&
        (e.mode() == Mode::Insert || e.mode() == Mode::Normal) && e.composition().raw.empty())
      writer::movePage(e, std::strcmp(key, "PageUp"));
    else
      e.Key(key, engine);

    auto check = [&](bool ok, const char* message) {
      if (ok) return;
      std::fprintf(stderr, "seed=%u step=%zu %s (size=%zu cursor=%zu mode=%s)\n", seed, step, message,
                   e.text().size(), e.cursor(), e.ModeName());
      for (size_t i = step + 1 - std::min(step + 1, recent.size()); i <= step; ++i)
        std::fprintf(stderr, "[%s]", recent[i % recent.size()]);
      std::fprintf(stderr, "\n");
      std::abort();
    };
    check(e.cursor() <= e.text().size(), "cursor out of range");
    check(e.text().size() <= Editor::kMaxText, "text limit");
    check(e.composition().raw.size() <= Engine::kMaxInput, "preedit limit");
    check(e.composition().caret <= e.composition().raw.size(), "preedit caret");
    for (auto r : e.SelectionRanges()) check(r.start <= r.end && r.end <= e.text().size(), "selection");
    if (step % 127 == 0) {
      check(writer::locate(e).number >= 1, "cursor missing from layout");
      writer::Format format{bool(step & 1), bool(step & 2)};
      check(writer::pack(e.text(), format, bytes) == writer::Error::Ok, "encoding limit");
      check(writer::validate(bytes.view()) == writer::Error::Ok, "invalid text");
      check(writer::unpack(bytes.view(), format) == e.text(), "text changed on round trip");
    }
  }
}
}  // namespace

int main(int argc, char** argv) {
  auto count = argc > 1 ? std::strtoul(argv[1], nullptr, 10) : 24;
  auto steps = argc > 2 ? std::strtoul(argv[2], nullptr, 10) : 1000;
  auto first = argc > 3 ? std::strtoul(argv[3], nullptr, 10) : 1;
  for (size_t i = 0; i < count; ++i) {
    std::fprintf(stderr, "seed %zu\r", first + i);
    run(first + i, steps);
  }
  std::fprintf(stderr, "OK: %lu keys across %lu seeds\n", count * steps, count);
}
