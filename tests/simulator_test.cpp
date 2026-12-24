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
};
}  // namespace

TEST(simulator, real_sdl_events_to_hid_ime_autosave_and_sync) {
  Session s;
  s.tick();
  const auto& d = s.sim.device();
  ASSERT(d.connected());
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
