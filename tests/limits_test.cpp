#include "editor.h"
#include "test_framework.h"

using namespace szvim;

TEST(limits, one_long_insert_remains_a_single_undo) {
  Engine engine;
  Editor editor({}, true);
  editor.Key("i", engine);
  for (size_t n = 0; n < Editor::kMaxText; ++n) editor.Key("a", engine);
  ASSERT_EQ(editor.text().size(), Editor::kMaxText);
  const size_t before = editor.revision();
  editor.Key("x", engine);
  ASSERT(!editor.message().empty());
  ASSERT_EQ(editor.revision(), before);
  ASSERT_EQ(editor.text(), Text(Editor::kMaxText, 'a'));
  ASSERT(editor.cursor() < editor.text().size());
  editor.Key("u", engine);
  ASSERT(editor.text().empty());
}

TEST(limits, multi_edit_key_cannot_partially_commit) {
  Engine engine;
  Text text = U"A\nB\nC\n" + Text(Editor::kMaxText - 12, 'x');
  Editor e(text, true);
  for (auto key : {"Ctrl+V", "j", "j", ">"}) e.Key(key, engine);
  ASSERT_EQ(e.text(), text);
  ASSERT_EQ(e.revision(), 0u);
  ASSERT(!e.message().empty());
  e.Key("x", engine);
  e.Key("u", engine);
  ASSERT_EQ(e.text(), text);
}

TEST(limits, cancel_oversized_prompts_and_blocks) {
  Engine engine;
  Editor e(Text(1000, '\n'), true);
  e.Key("Ctrl+V", engine);
  e.Key("G", engine);
  ASSERT(e.mode() == Mode::Normal);
  ASSERT(!e.message().empty());
  for (auto prefix : {":", "/"}) {
    e.Key(prefix, engine);
    for (size_t i = 0; i <= Editor::kMaxPrompt; ++i) e.Key("a", engine);
    ASSERT(e.mode() == Mode::Normal);
    ASSERT(!e.message().empty());
  }
  ASSERT_EQ(e.text(), Text(1000, '\n'));
}

TEST(limits, insertion_and_backspace_coalescing_preserves_undo) {
  Engine engine;
  Editor e(U"中文 English", true);
  for (auto k : {"a", "a", "b", "Backspace", "Backspace", "Backspace", "c", "Escape"}) e.Key(k, engine);
  ASSERT_EQ(e.text(), U"c文 English");
  e.Key("u", engine);
  ASSERT_EQ(e.text(), U"中文 English");
}
