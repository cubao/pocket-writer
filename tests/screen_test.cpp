#include "screen.h"

#include <array>

#include "fixtures.h"
#include "test_framework.h"

using namespace writer;

namespace {
using Frame = std::array<uint8_t, Screen::bytes>;
bool ink(const Frame& frame, int x, int y) {
  return !(frame[y * (Screen::width / 8) + x / 8] & (128 >> (x & 7)));
}
}  // namespace

TEST(screen, ciw_keeps_an_insertion_cell_after_a_full_soft_row) {
  for (bool numbers : {true, false}) {
    const size_t width = kColumns - (numbers ? kGutter : 0);
    const auto prefix = std::string(width - 1, 'x') + " ";
    for (auto suffix : {"", "\nnext"}) {
      test::Fixture f;
      f.tmp.put("a.txt", prefix + "blue" + suffix);
      Workspace app(f.docs);
      app.start("a.txt", width + 2);
      if (!numbers) {
        for (char ch : std::string_view(":set nonu")) app.key(std::string(1, ch), 0);
        app.key("Enter", 0);
      }
      for (auto key : {"c", "i", "w"}) app.key(key, 1);
      const auto& editor = *app.editor();
      const auto at = locate(editor);
      ASSERT_EQ(editor.cursor(), width);
      ASSERT_EQ(at.number, 1u);
      ASSERT_EQ(at.column, width);
      ASSERT_EQ(at.row, 1u);
      ASSERT_EQ(at.offset, 0u);
      std::array<uint8_t, Screen::bytes> pixels;
      Screen(pixels.data()).draw(app, true);
      const int x = numbers ? 76 : 16;
      ASSERT(!(pixels[80 * 100 + x / 8] & (128 >> (x % 8))));
      ASSERT_EQ(pixels[52 * 100 + 98], 255u);
      app.key("F2", 2);
      app.key("r", 3);
      ASSERT_EQ(locate(editor).row, 1u);
      ASSERT_EQ(locate(editor).offset, 1u);
      app.key("Escape", 4);
      ASSERT_EQ(locate(editor).offset, 0u);
    }
  }
}

TEST(screen, ciw_can_fill_the_last_cell_before_a_wrapped_tab) {
  const size_t width = kColumns - kGutter;
  test::Fixture f;
  f.tmp.put("a.txt", std::string(width - 2, 'x') + " blue\tsky");
  Workspace app(f.docs);
  app.start("a.txt", width);
  for (auto key : {"c", "i", "w"}) app.key(key, 0);
  const auto& editor = *app.editor();
  ASSERT_EQ(editor.cursor(), width - 1);
  ASSERT_EQ(locate(editor).row, 0u);
  ASSERT_EQ(locate(editor).offset, width - 1);
  app.key("F2", 1);
  app.key("r", 2);
  ASSERT_EQ(locate(editor).row, 1u);
  ASSERT_EQ(locate(editor).offset, 0u);
  app.key("Escape", 3);
  ASSERT_EQ(locate(editor).row, 0u);
  ASSERT_EQ(locate(editor).offset, width - 1);
}

TEST(screen, wrapping_tabs_wide_characters_and_final_empty_line) {
  szvim::Editor editor(szvim::Text(58, 'a') + U"中\tb\n\n");
  Lines lines(editor);
  Line l;
  ASSERT(lines.next(l));
  ASSERT_EQ(l.end, 58u);
  ASSERT(!l.final);
  ASSERT(lines.next(l));
  ASSERT_EQ(l.column, 58u);
  ASSERT_EQ(l.first, 58u);
  ASSERT(l.final);
  ASSERT(lines.next(l));
  ASSERT_EQ(l.number, 2u);
  ASSERT_EQ(l.first, l.end);
  ASSERT(lines.next(l));
  ASSERT_EQ(l.number, 3u);
  ASSERT(!lines.next(l));
  editor.Sync({}, 60, 60);
  auto cursor = locate(editor);
  ASSERT_EQ(cursor.row, 1u);
  ASSERT_EQ(cursor.offset, 6u);
  ASSERT_EQ(cursor.column, 64u);
}

TEST(screen, page_keys_and_candidates) {
  test::Fixture f;
  f.tmp.put("a.txt", std::string(6144, 'a'));
  Workspace app(f.docs);
  app.start();
  app.key("PageDown", 0);
  ASSERT_EQ(app.editor()->cursor(), 590u);
  app.key("PageUp", 1);
  ASSERT_EQ(app.editor()->cursor(), 0u);
  for (auto key : {"i", "s", "h", "i", "PageDown"}) app.key(key, 2);
  ASSERT_EQ(app.editor()->cursor(), 0u);
  ASSERT_EQ(app.editor()->composition().page, 1u);
  ASSERT(!app.dirty());
}

TEST(screen, framebuffer_and_cursor_limits) {
  test::Fixture f;
  f.tmp.put("三月.txt", "中文\ta\n" + std::string(6000, '\n') + std::string(59, 'x') + "𠮷");
  Workspace app(f.docs);
  app.start();
  std::array<uint8_t, Screen::bytes + 2> buf{};
  Screen screen(buf.data() + 1);
  auto draw = [&]() {
    screen.draw(app, true);
    ASSERT(!buf.front() && !buf.back());
    ASSERT_EQ(buf[1], 255);
    ASSERT_EQ(buf[38 * 100 + 3], 0);
  };
  draw();
  // A rendered Chinese glyph has real ink in both halves.
  for (int x : {76, 88, 100, 112}) {
    bool ink = false;
    for (int y = 46; y < 70; ++y)
      if (buf[1 + 100 * y + (x + 4) / 8] != 255) ink = true;
    ASSERT(ink);
  }
  for (auto key : {"Ctrl+V", "j",   "l",        "Escape", "G",      "A",      "n",      "i",      "h",
                   "a",      "o",   "PageDown", "Escape", "Escape", "F1",     "Escape", "Ctrl+O", "r",
                   "Home",   "End", "F2",       "n",      "i",      "Escape", "Escape", "d",      "Escape"}) {
    app.key(key, 0);
    draw();
  }
  screen.row(100, "oversize row");
  screen.row(0, std::string(600, 'x'), true, std::string(1000, 'y'));
  ASSERT(!buf.front() && !buf.back());
}

TEST(screen, candidates_follow_caret_and_escape_restores_occluded_text) {
  test::Fixture f;
  f.tmp.put("a.txt", "one blue sky\nsecond line\nthird line\nlast line");
  Workspace app(f.docs);
  app.start("a.txt", 4);
  app.key("i", 0);
  Frame frame;
  Screen screen(frame.data());
  screen.draw(app, true);
  const auto before = frame;
  for (auto key : {"n", "i", "h", "a", "o"}) app.key(key, 1);
  screen.draw(app, true);
  // Cursor x=124, panel begins one cell to the left on the next row.
  ASSERT(ink(frame, 112, 72) && ink(frame, 112, 155));
  ASSERT(!ink(frame, 124, 100));
  ASSERT(ink(frame, 124, 102) && ink(frame, 124, 131));
  ASSERT(std::equal(before.begin(), before.begin() + 72 * 100, frame.begin()));
  const auto first = frame;
  app.key("PageDown", 2);
  screen.draw(app, true);
  ASSERT(frame != first);
  app.key("PageUp", 3);
  screen.draw(app, true);
  ASSERT_EQ(frame, first);
  app.key("Home", 4);
  screen.draw(app, true);
  ASSERT(ink(frame, 112, 72));
  ASSERT(app.editor()->composition().candidates.empty());
  app.key("End", 5);
  screen.draw(app, true);
  ASSERT_EQ(frame, first);
  app.key("Escape", 6);
  screen.draw(app, true);
  ASSERT_EQ(frame, before);
  ASSERT(!app.dirty());
}

TEST(screen, candidates_flip_above_the_last_visible_line_and_stay_inside_the_right_edge) {
  test::Fixture f;
  f.tmp.put("a.txt", std::string(9, '\n') + std::string(58, 'x'));
  Workspace app(f.docs);
  app.start("a.txt", 0);
  for (auto key : {"G", "A"}) app.key(key, 0);
  Frame frame;
  Screen screen(frame.data());
  screen.draw(app, true);
  const auto before = frame;
  for (auto key : {"s", "h", "i"}) app.key(key, 1);
  screen.draw(app, true);
  for (int y = 212; y < 296; ++y) {
    ASSERT(ink(frame, 783, y));
    ASSERT(!ink(frame, 784, y));
  }
  ASSERT(std::equal(before.begin() + 29600, before.begin() + 38400, frame.begin() + 29600));
  app.key("Escape", 2);
  screen.draw(app, true);
  ASSERT_EQ(frame, before);
}

TEST(screen, search_and_file_name_use_their_own_preedit_anchor) {
  test::Fixture f;
  Workspace app(f.docs);
  app.start();
  Frame frame;
  Screen screen(frame.data());
  app.key("/", 0);
  app.key("F2", 1);
  for (size_t i = 0; i < 80; ++i) app.key("x", 2);
  for (auto key : {"F2", "n", "i"}) app.key(key, 3);
  screen.draw(app, true);
  ASSERT(ink(frame, 783, 298) && ink(frame, 783, 381));
  ASSERT(ink(frame, 760, 403));
  for (auto key : {"Escape", "Escape", "Ctrl+O", "n", "F2", "n", "i"}) app.key(key, 4);
  ASSERT_EQ(app.page(), Page::New);
  ASSERT_EQ(app.prompt()->composition().raw, "ni");
  screen.draw(app, true);
  ASSERT(ink(frame, 16, 130));
  ASSERT(ink(frame, 16, 156) && ink(frame, 16, 239));
  app.key(" ", 5);
  ASSERT_EQ(app.prompt()->text(), U"你");
  screen.draw(app, true);
  ASSERT(!ink(frame, 16, 239));
}

TEST(screen, double_pinyin_previews_the_prefix_that_space_will_commit) {
  test::Fixture f;
  Workspace app(f.docs);
  app.configure("ziranma", "dvorak4tzx");
  app.start();
  for (char key : std::string_view("f;fv")) app.key(app.remap(key), 0);  // i nih
  const auto& editor = *app.editor();
  ASSERT_EQ(editor.composition().raw, "nih");
  Frame frame;
  Screen(frame.data()).draw(app, true);
  for (int x = 76; x < 97; ++x) ASSERT(ink(frame, x, 97));
  ASSERT(ink(frame, 100, 97) && !ink(frame, 104, 97) && ink(frame, 106, 97));
  app.key(" ", 1);
  ASSERT_EQ(editor.text(), U"你");
  ASSERT_EQ(editor.composition().raw, "h");
  app.key(app.remap('r'), 2);
  app.key(" ", 3);
  ASSERT_EQ(editor.text(), U"你好");
}

TEST(screen, balancing_and_clipping_preserve_number_keys_and_full_choices) {
  test::Fixture f;
  Workspace app(f.docs);
  app.start();
  Frame frame;
  Screen screen(frame.data());
  for (char key : std::string_view("inihaoshijie")) app.key(std::string(1, key), 0);
  screen.draw(app, true);
  // Four full phrases fit the first row. The fifth choice starts row two.
  ASSERT(ink(frame, 64, 72) && !ink(frame, 620, 72));
  const auto& c = app.editor()->composition();
  ASSERT(c.candidates.size() >= 9);
  const auto fifth = c.candidates[4];
  const auto suffix = c.raw.substr(fifth.consumed);
  app.key("5", 1);
  ASSERT_EQ(app.editor()->text(), szvim::Decode(fifth.text));
  ASSERT_EQ(c.raw, suffix);

  test::Fixture other;
  Workspace phrases(other.docs);
  phrases.start();
  for (char key : std::string_view("iwomenjintiankaishiyongpinyinshurufaxiezuo"))
    phrases.key(std::string(1, key), 2);
  screen.draw(phrases, true);
  const auto& choices = phrases.editor()->composition().candidates;
  ASSERT(choices.size() >= 3);
  const auto third = szvim::Decode(choices[2].text);
  ASSERT(third.size() > 10);
  // The abbreviated forms for choices two and three must still differ.
  bool different = false;
  for (int y = 102; y < 126; ++y)
    for (int x = 0; x < 96; ++x) different |= ink(frame, 412 + x, y) != ink(frame, 544 + x, y);
  ASSERT(different);
  phrases.key("3", 3);
  ASSERT_EQ(phrases.editor()->text(), third);
}

TEST(screen, preedit_surfaces_veto_and_input_limit) {
  test::Fixture f;
  Workspace app(f.docs);
  app.start();
  std::array<uint8_t, Screen::bytes> pixels;
  Screen screen(pixels.data());
  auto banner = [&]() {
    screen.draw(app, true);
    return pixels[436 * 100 + 2] == 0;
  };
  for (auto key : {"i", "n", "i", "h", "a", "o"}) app.key(key, 1);
  ASSERT(!banner());
  ASSERT(ink(pixels, 76, 97));
  app.request(Action::Sleep);
  ASSERT(banner());
  ASSERT_EQ(app.takeAction(), Action::None);
  ASSERT_EQ(app.editor()->composition().raw, "nihao");
  app.key("Escape", 2);
  ASSERT(!banner());
  for (size_t i = 0; i < szvim::Engine::kMaxInput; ++i) app.key("a", 3);
  ASSERT(banner());
  app.key("Backspace", 4);
  ASSERT(!banner());
  const auto sentence = app.editor()->composition().candidates.front().text;
  ASSERT(szvim::Decode(sentence).size() > 30);
  app.key(" ", 5);
  ASSERT_EQ(app.editor()->text(), szvim::Decode(sentence));
}
