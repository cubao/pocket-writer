#include "screen.h"

#include <array>

#include "fixtures.h"
#include "test_framework.h"

using namespace writer;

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

TEST(screen, preedit_surfaces_veto_and_input_limit) {
  test::Fixture f;
  Workspace app(f.docs);
  app.start();
  std::array<uint8_t, Screen::bytes> pixels;
  Screen screen(pixels.data());
  auto banner = [&]() {
    screen.draw(app, true);
    return pixels[355 * 100 + 2] == 0;
  };
  for (auto key : {"i", "n", "i", "h", "a", "o"}) app.key(key, 1);
  ASSERT(!banner());
  ASSERT_EQ(pixels[414 * 100 + 2], 0u);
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
}
