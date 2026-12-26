#include "workspace.h"

#include "fixtures.h"
#include "test_framework.h"

using namespace writer;

namespace {
struct Session : test::Fixture {
  Workspace app{docs};
  uint32_t now = 0;
  void key(const std::string& k) { app.key(k, now++); }
  void type(std::string_view s) {
    for (char c : s) key(c == 27 ? "Escape" : c == '\n' ? "Enter" : std::string(1, c));
  }
  void pinyinMenu() {
    key("F1");
    for (const auto& item : Workspace::kMenu) {
      if (item.command == MenuItem::Pinyin) break;
      key("ArrowDown");
    }
    key("Enter");
    ASSERT_EQ(app.page(), Page::Pinyin);
  }
};
}  // namespace

TEST(workspace, edit_save_switch_reopen) {
  Session s;
  auto& w = s.app;
  w.start();
  ASSERT_EQ(w.name(), "draft.txt");
  s.type("inihao ,shijie !\033:w\n");
  ASSERT(!w.dirty());
  ASSERT_EQ(s.tmp.get("draft.txt"), "你好，世界！");
  s.type(":new other.md\ni");
  s.key("F2");
  s.type("text\nsecond line\033gt");
  ASSERT_EQ(w.name(), "draft.txt");
  ASSERT_EQ(w.editor()->text(), U"你好，世界！");
  ASSERT_EQ(s.tmp.get("other.md"), "text\nsecond line");
  s.type("gT");
  ASSERT_EQ(w.name(), "other.md");
  s.type("ccchanged\033:q\n");
  ASSERT(w.dirty());
  ASSERT_EQ(w.page(), Page::Editor);
  s.type(":q!\n");
  ASSERT_EQ(w.page(), Page::Files);
  s.key("Enter");
  ASSERT_EQ(w.editor()->text(), U"text\nsecond line");
  s.type(":w copy\n");
  ASSERT_EQ(w.name(), "copy.txt");
  ASSERT_EQ(s.tmp.get("copy.txt"), "text\nsecond line");
}

TEST(workspace, idle_and_continuous_autosave_survive_rollover) {
  Session s;
  auto& w = s.app;
  w.start();
  s.now = UINT32_MAX - 100;
  s.type("inihao ");
  ASSERT(w.dirty());
  ASSERT(!w.tick(s.now + 100));
  ASSERT(w.tick(s.now + Workspace::kIdleSave));
  ASSERT_EQ(s.tmp.get("draft.txt"), "你好");
  s.key("F2");
  s.now = 5000;
  for (int i = 0; i < 15; ++i) {
    s.key("a");
    ASSERT(!w.tick(s.now));
    s.now += 999;
  }
  s.key("b");
  ASSERT(w.tick(s.now));
  ASSERT_EQ(s.tmp.get("draft.txt"), "你好" + std::string(15, 'a') + "b");
}

TEST(workspace, sync_reloads_same_file_and_preserves_bom_crlf) {
  Session s;
  auto& w = s.app;
  const std::string bom = "\xef\xbb\xbf";
  s.tmp.put("书稿.txt", bom + "alpha\r\nbeta");
  w.start("书稿.txt");
  s.type("GAnihao ");
  w.request(Action::Sync);
  ASSERT_EQ(w.takeAction(), Action::Sync);
  ASSERT_EQ(w.takeAction(), Action::None);
  ASSERT_EQ(w.page(), Page::Suspended);
  ASSERT(!w.editor());
  ASSERT_EQ(s.tmp.get("书稿.txt"), bom + "alpha\r\nbeta你好");
  s.tmp.put("书稿.txt", "changed");
  s.type("iirrelevant");
  w.resume();
  ASSERT_EQ(w.editor()->text(), U"changed");
  ASSERT(w.editor()->cursor() < w.editor()->text().size());
  ASSERT(!w.dirty());
}

TEST(workspace, blocked_transition_does_not_drop_text_or_preedit) {
  Session s;
  auto& w = s.app;
  w.start();
  s.type("inihao shijie");
  w.request(Action::Sync);
  ASSERT_EQ(w.takeAction(), Action::None);
  ASSERT_EQ(w.editor()->composition().raw, "shijie");
  s.type(" \033");
  s.files.failWrite = true;
  w.request(Action::Sleep);
  ASSERT_EQ(w.takeAction(), Action::None);
  ASSERT(w.dirty());
  ASSERT_EQ(w.editor()->text(), U"你好世界");
  ASSERT(w.saveFailed());
  s.files.failWrite = false;
  s.tmp.put("draft.txt", "external");
  s.type(":sync\n");
  ASSERT_EQ(w.takeAction(), Action::None);
  ASSERT(w.dirty());
  ASSERT_EQ(s.tmp.get("draft.txt"), "external");
  s.type(":w rescue\n");
  ASSERT(!w.dirty());
  ASSERT(!w.saveFailed());
  ASSERT_EQ(s.tmp.get("rescue.txt"), "你好世界");
  s.type(":sync\n");
  ASSERT_EQ(w.takeAction(), Action::Sync);
}

TEST(workspace, file_browser_and_chinese_name) {
  Session s;
  auto& w = s.app;
  w.start();
  s.type(":Te\nn");
  ASSERT_EQ(w.page(), Page::New);
  s.key("F2");
  s.type("zhongwen \n");
  ASSERT_EQ(w.name(), "中文.txt");
  s.type(":wq\nr");
  s.key("Home");
  s.type("new-\ndn");
  ASSERT(s.files.exists("new-中文.txt"));
  s.type("dy");
  ASSERT(!s.files.exists("new-中文.txt"));
  s.type("u\n");
  ASSERT_EQ(w.name(), "new-中文.txt");
  s.type(":e draft\n");
  ASSERT_EQ(w.name(), "draft.txt");
}

TEST(workspace, input_preferences_and_actions) {
  Session s;
  auto& w = s.app;
  w.start();
  s.type(":ime xiaohe\ninihc \033:layout dvorak-mod\n");
  ASSERT_EQ(w.editor()->text(), U"你好");
  ASSERT_EQ(w.remap('Q'), ":");
  ASSERT_EQ(std::string(w.layout()), "dvorak4tzx");
  s.type(":ble\n");
  ASSERT_EQ(w.takeAction(), Action::Keyboard);
  s.key("F1");
  s.type("jjjjj\n");
  ASSERT_EQ(w.takeAction(), Action::Sync);
  ASSERT_EQ(s.tmp.get("draft.txt"), "你好");
}

TEST(workspace, layout_aliases_and_invalid_input) {
  Session s;
  auto& app = s.app;
  app.start();
  for (const char* name :
       {"dvorak(mod)", "Dvorak (Mod)", "DVORAK-MOD", "dvorak4tzx", "dvorak_mod", "dvorakmod"}) {
    s.type(":layout qwerty\n");
    s.type(std::string(":layout ") + name + "\n");
    ASSERT_EQ(std::string(app.layout()), "dvorak4tzx");
    ASSERT_EQ(app.remap('f'), "i");
    ASSERT_EQ(app.remap(','), "w");
  }
  s.type(":layout invalid\n");
  ASSERT_EQ(std::string(app.layoutLabel()), "Dvorak (Mod)");
  ASSERT_EQ(app.notice(), "未知键盘布局");
  app.configure("full", "Colemak");
  ASSERT_EQ(std::string(app.layout()), "colemak");
  app.configure("full", "dvorak（mod）");
  ASSERT_EQ(std::string(app.layout()), "dvorak4tzx");
  ASSERT(app.remap('\0').empty() && app.remap('\x7f').empty());
}

TEST(workspace, pinyin_menu_examples_match_the_selected_engine) {
  Session s;
  auto& w = s.app;
  w.configure("full", "dvorak4tzx");
  w.start();
  for (size_t i = 0; i < std::size(Workspace::kSchemes); ++i) {
    const auto& scheme = Workspace::kSchemes[i];
    s.pinyinMenu();
    if (i) s.key("ArrowDown");
    ASSERT_EQ(w.choiceIndex(), i);
    s.key("Enter");
    ASSERT_EQ(std::string_view(w.scheme()), std::string_view(scheme.id));
    ASSERT_EQ(&w.pinyin(), &scheme);
    ASSERT_EQ(std::string_view(w.layout()), "dvorak4tzx");
    for (const auto& layout : Workspace::kLayouts) {
      std::string mapped;
      for (char cap : layout.keycaps(scheme.example)) mapped += layout.map(cap);
      ASSERT_EQ(mapped, scheme.example);
    }
    s.type("i");
    s.type(scheme.example);
    const auto& c = w.editor()->composition();
    ASSERT(!c.candidates.empty());
    ASSERT_EQ(c.candidates.front().text, "你好");
    ASSERT_EQ(c.candidates.front().consumed, int(c.raw.size()));
    s.type("\033\033");
    ASSERT(!w.dirty());
  }
  s.type(":ime ziranma\n");
  ASSERT_EQ(w.keyLayout().keycaps(w.pinyin().example), ";fvr");
  s.type(":ime unknown\n");
  ASSERT_EQ(w.notice(), "未知拼音方案");
  s.pinyinMenu();
  ASSERT_EQ(w.choiceIndex(), 1u);
  s.key("F1");
  ASSERT_EQ(w.page(), Page::Editor);
}

TEST(workspace, pinyin_change_keeps_search_and_caret_and_resets_only_stale_candidates) {
  Session s;
  auto& w = s.app;
  w.start();
  s.type("/vswf");
  s.pinyinMenu();
  s.type("j\n");
  const auto& c = w.editor()->composition();
  ASSERT_EQ(w.editor()->mode(), szvim::Mode::Search);
  ASSERT(!c.candidates.empty());
  ASSERT_EQ(c.candidates.front().text, "中文");
  s.key("ArrowLeft");
  s.key("PageDown");
  ASSERT_EQ(c.caret, 2u);
  ASSERT_EQ(c.page, 1u);
  s.pinyinMenu();
  s.key("Enter");
  ASSERT_EQ(c.page, 1u);
  s.pinyinMenu();
  s.type("k\n");
  ASSERT_EQ(c.page, 0u);
  ASSERT_EQ(c.caret, 2u);
  ASSERT_EQ(c.raw, "vswf");
  ASSERT(c.candidates.empty());
  ASSERT(!w.dirty() && w.editor()->search().empty());
  s.type("\033\033");
  ASSERT_EQ(w.editor()->mode(), szvim::Mode::Normal);
}

TEST(workspace, retains_one_text_allocation_between_files) {
  Session s;
  s.tmp.put("a.txt", std::string(6144, 'x'));
  s.tmp.put("b.txt", "second");
  s.app.start();
  const auto* storage = s.app.editor()->text().data();
  s.type("gt");
  ASSERT_EQ(s.app.editor()->text(), U"second");
  ASSERT_EQ(s.app.editor()->text().data(), storage);
  s.type(":Te\ng\n");
  ASSERT_EQ(s.app.editor()->text().size(), 6144u);
  ASSERT_EQ(s.app.editor()->text().data(), storage);
}

TEST(workspace, remember_unicode_cursor_on_return_and_clean_sleep) {
  Session s;
  s.tmp.put("稿.txt", "甲乙丙\n丁戊己\n");
  s.tmp.put("a.txt", "other");
  auto& w = s.app;
  w.start("稿.txt", 5);
  ASSERT_EQ(w.editor()->cursor(), 5u);
  s.key("Ctrl+O");
  ASSERT_EQ(w.cursor(), 5u);
  s.key("Escape");
  ASSERT_EQ(w.editor()->cursor(), 5u);
  s.type("l");
  w.request(Action::Sleep);
  ASSERT_EQ(w.takeAction(), Action::Sleep);
  ASSERT(!w.editor());
  ASSERT_EQ(w.cursor(), 6u);

  Workspace wake(s.docs);
  wake.start(w.name(), w.cursor());
  ASSERT_EQ(wake.editor()->cursor(), 6u);
  ASSERT_EQ(wake.editor()->mode(), szvim::Mode::Normal);
  // A shorter file or a newly inserted line break must leave a valid Normal cursor.
  wake.request(Action::Sync);
  s.tmp.put("稿.txt", "甲乙丙丁戊己\n后文");
  wake.resume();
  ASSERT_EQ(wake.editor()->cursor(), 5u);
  Workspace shortened(s.docs);
  shortened.start("a.txt", 65535);
  ASSERT_EQ(shortened.editor()->cursor(), 4u);
  Workspace fallback(s.docs);
  fallback.start("missing.txt", 65535);
  ASSERT_EQ(fallback.name(), "a.txt");
  ASSERT_EQ(fallback.cursor(), 0u);
}
