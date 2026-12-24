#include "keyboard.h"

#include <KeyboardReports.h>

#include "fixtures.h"
#include "test_framework.h"

namespace {
struct Input : test::Fixture {
  writer::Workspace app{docs};
  freeink::KeyboardReports reports;
  uint32_t now = 0;
  void feed(uint8_t mods = 0, uint8_t a = 0, uint8_t b = 0) {
    uint8_t bytes[] = {mods, 0, a, b, 0, 0, 0, 0};
    reports.feed(bytes, sizeof(bytes), now++);
  }
  std::string read() {
    freeink::KeyEvent ev;
    return reports.pop(ev, now) ? writer::editorKey(app, ev) : "";
  }
};
}  // namespace

TEST(keyboard, map_excludes_consumer_mouse_and_padding) {
  freeink::KeyboardMap map;
  uint8_t desc[] = {0x05, 0x07, 0x85, 0x02, 0x81, 0x02, 0xa4, 0x05, 0x0c, 0x85, 0x03,
                    0x81, 0x02, 0xb4, 0x85, 0xff, 0x81, 0x00, 0x85, 0x04, 0x81, 0x01};
  map.read(desc, sizeof(desc));
  ASSERT(!map.accepts(0));
  ASSERT(map.accepts(2));
  ASSERT(!map.accepts(3));
  ASSERT(!map.accepts(4));
  ASSERT(map.accepts(255));
  map.read(desc, sizeof(desc) - 1);
  ASSERT(map.accepts(0));
}

TEST(keyboard, simultaneous_edges_typing_and_shortcuts) {
  Input s;
  s.app.start();
  s.feed(0, 0x0c);
  s.feed(0, 0x0c, 0x11);
  s.feed(0, 0x11);
  s.feed(0, 0x0c);
  s.feed(0, 0x2c);
  s.feed(0x10, 0x16);
  s.feed(0x10);
  s.feed();
  for (auto key : {"i", "n", "i", " ", "Ctrl+S"}) {
    ASSERT_EQ(s.read(), key);
    s.app.key(key, s.now++);
  }
  ASSERT(s.read().empty());
  ASSERT_EQ(s.tmp.get("draft.txt"), "你");
  s.feed(0x20, 0x33);
  s.feed(0x20);
  s.feed();
  s.feed(0x02);
  s.feed();
  s.feed(0x11, 0x19);
  s.feed(0x01, 0x2f);
  s.feed(0x01, 0x2c);
  s.feed();
  for (auto key : {":", "F2", "Ctrl+V", "Ctrl+[", "F2"}) ASSERT_EQ(s.read(), key);
  ASSERT(s.read().empty());
}

TEST(keyboard, compact_reports_modifier_taps_and_rollover) {
  Input s;
  uint8_t compact[] = {0x02, 0x04, 0, 0, 0, 0, 0};
  uint8_t withId[] = {0x03, 0, 0, 0x05, 0, 0, 0, 0, 0};
  s.reports.feed(compact, 7, 0);
  s.reports.feed(withId, 9, 1);
  s.feed(0, 1, 1);
  s.feed(0, 0x05);
  s.feed();
  s.feed(1);
  s.feed();
  s.feed(2);
  s.now += 500;
  s.feed();
  s.reports.feed(compact, 2, 0);
  s.feed(0x08, 0x04);
  ASSERT_EQ(s.read(), "A");
  ASSERT_EQ(s.read(), "b");
  ASSERT_EQ(s.read(), "F2");
  ASSERT(s.read().empty());
  ASSERT(s.read().empty());
  ASSERT(s.reports.takeOverflow());
  ASSERT(!s.reports.takeOverflow());
}

TEST(keyboard, bounded_repeat_and_no_held_key_after_disconnect) {
  Input s;
  s.now = UINT32_MAX - 100;
  s.feed(0, 0x2a);
  ASSERT_EQ(s.read(), "Backspace");
  s.now += 300;
  ASSERT(s.read().empty());
  s.now += 150;
  ASSERT_EQ(s.read(), "Backspace");
  ASSERT(s.read().empty());
  s.now += 65;
  ASSERT_EQ(s.read(), "Backspace");
  s.now += 2500;
  ASSERT(s.read().empty());
  s.feed(0, 0x50);
  ASSERT_EQ(s.read(), "ArrowLeft");
  s.reports.release();
  s.now += 500;
  ASSERT(s.read().empty());
  s.feed(0, 0x50);
  ASSERT_EQ(s.read(), "ArrowLeft");
  s.feed();
  s.now += 500;
  ASSERT(s.read().empty());
  s.feed(0, 0x04);
  s.now += 500;
  s.feed(0, 0x04, 0x04);
  ASSERT_EQ(s.read(), "a");
  ASSERT(s.read().empty());
}

TEST(keyboard, queue_and_layout) {
  Input s;
  s.app.configure("full", "dvorak");
  for (size_t i = 0; i < s.reports.capacity + 1; ++i) {
    s.feed(0, 0x07);
    s.feed();
  }
  ASSERT(s.reports.takeOverflow());
  for (size_t i = 0; i < s.reports.capacity; ++i) ASSERT_EQ(s.read(), "e");
  ASSERT(s.read().empty());
}
