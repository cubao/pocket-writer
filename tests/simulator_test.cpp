#include "simulator.h"

#include "fixtures.h"
#include "test_framework.h"

namespace {
using namespace writer;
struct Session : test::Fixture {
  struct Video {
    Video() {
      if (SDL_Init(SDL_INIT_VIDEO)) throw std::runtime_error(SDL_GetError());
    }
    ~Video() { SDL_Quit(); }
  } video;
  host::Simulator sim{docs};
  uint32_t now = 50;

  void key(SDL_Scancode code, bool pressed) {
    SDL_Event event{};
    event.type = pressed ? SDL_KEYDOWN : SDL_KEYUP;
    event.key.keysym.scancode = code;
    ASSERT(SDL_PushEvent(&event) == 1);
  }
  void tap(SDL_Scancode code) {
    key(code, true);
    key(code, false);
  }
  void quit() {
    SDL_Event event{};
    event.type = SDL_QUIT;
    ASSERT(SDL_PushEvent(&event) == 1);
  }
  void type(const char* text) {
    for (; *text; ++text) tap(*text == ' ' ? SDL_SCANCODE_SPACE : SDL_Scancode(SDL_SCANCODE_A + *text - 'a'));
  }
  void tick() { ASSERT(sim.step(++now)); }
  void selectQwerty() {
    tap(SDL_SCANCODE_F4);
    for (int i = 0; i < 6; ++i) tap(SDL_SCANCODE_F8);
    tap(SDL_SCANCODE_F4);
    tap(SDL_SCANCODE_F7);
    tap(SDL_SCANCODE_F7);
    tap(SDL_SCANCODE_F4);
    tick();
    ASSERT_EQ(std::string(sim.device().app().layout()), "qwerty");
  }
};
}  // namespace

TEST(simulator, real_sdl_events_to_hid_ime_autosave_and_sync) {
  Session s;
  s.tick();
  const auto& d = s.sim.device();
  ASSERT(d.connected());
  s.selectQwerty();
  s.type("inihao");
  s.quit();
  s.tick();
  ASSERT_EQ(d.app().editor()->composition().raw, "nihao");
  s.tap(SDL_SCANCODE_SPACE);
  s.tap(SDL_SCANCODE_LSHIFT);
  s.type("x");
  s.key(SDL_SCANCODE_LSHIFT, true);
  s.tap(SDL_SCANCODE_A);
  s.key(SDL_SCANCODE_LSHIFT, false);
  s.tap(SDL_SCANCODE_ESCAPE);
  s.tick();
  ASSERT_EQ(d.app().editor()->text(), U"你好xA");
  s.now += Workspace::kIdleSave;
  s.tick();
  ASSERT_EQ(s.tmp.get("draft.txt"), "你好xA");
  s.key(SDL_SCANCODE_LSHIFT, true);
  s.tap(SDL_SCANCODE_SEMICOLON);
  s.key(SDL_SCANCODE_LSHIFT, false);
  s.type("sync");
  s.tap(SDL_SCANCODE_RETURN);
  s.tick();
  ASSERT_EQ(d.mode(), Device::Mode::Sharing);
  s.tmp.put("draft.txt", "电脑回写");
  s.tap(SDL_SCANCODE_ESCAPE);
  s.tick();
  ASSERT_EQ(d.app().editor()->text(), U"电脑回写");
  ASSERT(d.connected());
  s.quit();
  ASSERT(!s.sim.step(s.now++));
}

TEST(simulator, buttons_and_checked_close) {
  Session s;
  s.tick();
  s.tap(SDL_SCANCODE_F4);
  s.tick();
  ASSERT_EQ(s.sim.device().app().page(), Page::Menu);
  s.tap(SDL_SCANCODE_F3);
  s.selectQwerty();
  s.type("izhongwen ");
  s.files.failWrite = true;
  s.quit();
  s.tick();
  ASSERT(s.sim.device().app().saveFailed());
  s.files.failWrite = false;
  s.quit();
  ASSERT(!s.sim.step(s.now++));
  ASSERT_EQ(s.tmp.get("draft.txt"), "中文");
}

TEST(simulator, dvorak_mod_physical_keys_to_vim_pinyin_and_save) {
  Session s;
  s.tick();
  const auto& app = s.sim.device().app();
  // No layout picker or command required at first boot.
  ASSERT_EQ(std::string(app.layout()), "dvorak4tzx");
  // Physical US keys f ; f v a s translate to i n i h a o.
  s.type("f");
  s.tap(SDL_SCANCODE_SEMICOLON);
  s.type("fvas");
  s.tick();
  ASSERT_EQ(app.editor()->composition().raw, "nihao");
  s.tap(SDL_SCANCODE_SPACE);
  s.key(SDL_SCANCODE_LCTRL, true);
  s.tap(SDL_SCANCODE_S);
  s.key(SDL_SCANCODE_LCTRL, false);
  s.tick();
  ASSERT_EQ(s.tmp.get("draft.txt"), "你好");
  s.tap(SDL_SCANCODE_F2);
  s.type("fg");
  s.tap(SDL_SCANCODE_ESCAPE);
  s.tick();
  ASSERT_EQ(app.editor()->text(), U"你好iu");
  // Shift+Q and comma produce :w on Dvorak (Mod).
  s.key(SDL_SCANCODE_LSHIFT, true);
  s.tap(SDL_SCANCODE_Q);
  s.key(SDL_SCANCODE_LSHIFT, false);
  s.tap(SDL_SCANCODE_COMMA);
  s.tap(SDL_SCANCODE_RETURN);
  s.tick();
  ASSERT_EQ(s.tmp.get("draft.txt"), "你好iu");
  ASSERT(!app.dirty());
}

TEST(simulator, dvorak_mod_ciw_with_overlapping_keypresses) {
  Session s;
  s.tick();
  const auto& editor = *s.sim.device().app().editor();
  s.tap(SDL_SCANCODE_F);
  s.tap(SDL_SCANCODE_F2);
  s.type("s");
  s.tap(SDL_SCANCODE_SEMICOLON);
  s.type("d nogd lrt");  // one blue sky
  s.tap(SDL_SCANCODE_ESCAPE);
  s.tap(SDL_SCANCODE_0);
  s.tap(SDL_SCANCODE_COMMA);
  s.type("oo");  // 0wll
  s.tick();
  ASSERT_EQ(editor.text(), U"one blue sky");
  ASSERT_EQ(editor.cursor(), 6u);
  // Physical i f , -> ciw. All three may arrive during one panel refresh.
  for (auto code : {SDL_SCANCODE_I, SDL_SCANCODE_F, SDL_SCANCODE_COMMA}) s.key(code, true);
  for (auto code : {SDL_SCANCODE_I, SDL_SCANCODE_F, SDL_SCANCODE_COMMA}) s.key(code, false);
  s.tick();
  ASSERT_EQ(editor.mode(), szvim::Mode::Insert);
  ASSERT_EQ(editor.cursor(), 4u);
  ASSERT_EQ(editor.text(), U"one  sky");
  s.type("jdh");  // red
  s.tap(SDL_SCANCODE_ESCAPE);
  s.tick();
  ASSERT_EQ(editor.cursor(), 6u);
  ASSERT_EQ(editor.text(), U"one red sky");
  s.type("g");  // u
  s.tick();
  ASSERT_EQ(editor.text(), U"one blue sky");
}
