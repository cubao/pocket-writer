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

TEST(limits, large_operators_preserve_original_and_allow_small_follow_up_edits) {
  Engine engine;
  Text paragraph(Editor::kMaxText, U'字');
  Editor editor(paragraph, true);
  for (auto key : {"d", "G", "V", "G", "r", "x", "y", "y"}) editor.Key(key, engine);
  ASSERT_EQ(editor.text(), paragraph);
  ASSERT_EQ(editor.revision(), 0u);
  ASSERT(!editor.message().empty());
  for (auto key : {"x", "p", "u", "u"}) editor.Key(key, engine);
  ASSERT_EQ(editor.text(), paragraph);

  Text chunk(Editor::kMaxChange, U'甲');
  Editor cut(chunk, true);
  cut.Key("d", engine);
  cut.Key("d", engine);
  ASSERT(cut.text().empty());
  cut.Key("u", engine);
  ASSERT_EQ(cut.text(), chunk);
}

TEST(limits, indent_changes_only_whitespace_and_rolls_back_excessive_fanout) {
  Engine engine;
  Text original(5500, U'x');
  original += U"\n中\n\nlast";
  Editor editor(original, true);
  for (auto k : {">", "G"}) editor.Key(k, engine);
  ASSERT_EQ(editor.text(), U"    " + Text(5500, U'x') + U"\n    中\n\n    last");
  editor.Key("u", engine);
  ASSERT_EQ(editor.text(), original);

  Text many;
  for (size_t n = 0; n < 200; ++n) many += U"line\n";
  Editor all(many, true);
  for (auto k : {">", "G"}) all.Key(k, engine);
  ASSERT_EQ(all.text(), many);
  ASSERT_EQ(all.revision(), 0u);
  ASSERT(!all.message().empty());
}

TEST(limits, multiline_register_cannot_expand_to_unbounded_block_rows) {
  Engine engine;
  Text many;
  for (size_t n = 0; n < 1000; ++n) many += U"\n";
  many += U"abc";
  Editor e(many, true);
  for (auto k : {"y", "G", "G", "Ctrl+V", "p"}) e.Key(k, engine);
  ASSERT_EQ(e.text(), many);
  ASSERT_EQ(e.revision(), 0u);
  ASSERT(!e.message().empty());
}

TEST(limits, failed_paste_does_not_leave_a_partially_deleted_block) {
  Engine engine;
  Editor e(U"abc\ndef", true);
  for (auto key : {"Ctrl+V", "j", "l"}) e.Key(key, engine);
  e.Paste(Text(1000, '\n'));
  ASSERT_EQ(e.text(), U"abc\ndef");
  ASSERT_EQ(e.revision(), 0u);
  ASSERT(!e.message().empty());
  e.Key("x", engine);
  e.Key("u", engine);
  ASSERT_EQ(e.text(), U"abc\ndef");
}
