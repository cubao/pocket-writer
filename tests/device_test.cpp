#include "device.h"

#include <array>
#include <cstdio>

#include "fixtures.h"
#include "local_radios.h"
#include "test_framework.h"

namespace writer {
using host::radios;
namespace {
using M = Device::Mode;
struct X4 : test::Fixture {
  Device device{docs};
  uint32_t now = 1;
  std::array<uint8_t, Screen::bytes> pixels;
  Screen frame{pixels.data()};

  explicit X4(std::string_view layout = "qwerty") {
    radios = {};
    device.begin({}, "full", layout);
    ASSERT(device.paint(frame));
    ASSERT(!device.changed());
  }
  void tick() {
    device.tick(now++);
    if (device.changed()) device.paint(frame);
  }
  void press(Button b) { device.button(b, now++); }
  void choose(MenuItem::Command command) {
    press(Button::Confirm);
    for (const auto& item : Workspace::kMenu) {
      if (item.command == command) break;
      press(Button::Down);
    }
    press(Button::Confirm);
    tick();
  }
  void layouts() {
    choose(MenuItem::Layout);
    ASSERT_EQ(device.app().page(), Page::Layout);
  }
  void sync() {
    press(Button::Confirm);
    for (int i = 0; i < 5; ++i) press(Button::Down);
    press(Button::Confirm);
  }
  void type(std::string_view keys) {
    for (char key : keys) {
      uint8_t report[8]{};
      report[2] = key == ' ' ? 0x2c : key - 'a' + 4;
      radios.reports.feed(report, sizeof(report), 0);
      report[2] = 0;
      radios.reports.feed(report, sizeof(report), 0);
    }
    tick();
  }
};
}  // namespace

TEST(device, default_dvorak_mod_and_saved_layout_override) {
  X4 fresh("");
  const auto& app = fresh.device.app();
  ASSERT_EQ(std::string(app.layoutLabel()), "Dvorak (Mod)");
  ASSERT_EQ(app.remap('f'), "i");
  fresh.layouts();
  ASSERT_EQ(app.choiceIndex(), 2u);
  fresh.press(Button::Up);
  fresh.press(Button::Up);
  fresh.press(Button::Confirm);
  ASSERT_EQ(std::string(app.layout()), "qwerty");
  Workspace restored(fresh.docs);
  restored.configure(app.scheme(), app.layout());
  ASSERT_EQ(restored.remap('f'), "f");
  restored.configure("full", "invalid");
  ASSERT_EQ(std::string(restored.layout()), "dvorak4tzx");
}

TEST(device, layout_preview_cancel_and_apply_without_a_keyboard) {
  X4 s;
  const auto& app = s.device.app();
  ASSERT(!s.device.connected());
  s.layouts();
  const auto before = s.pixels;
  s.press(Button::Down);
  s.press(Button::Down);
  s.tick();
  ASSERT_EQ(std::string(Workspace::kLayouts[app.choiceIndex()].label()), "Dvorak (Mod)");
  ASSERT_EQ(app.remap('f'), "f");
  ASSERT(s.pixels != before);
  s.press(Button::Back);
  ASSERT_EQ(app.page(), Page::Menu);
  s.press(Button::Confirm);
  s.tick();
  ASSERT_EQ(s.pixels, before);
  s.press(Button::Right);
  s.press(Button::Right);
  s.press(Button::Confirm);
  ASSERT_EQ(app.page(), Page::Editor);
  ASSERT_EQ(std::string(app.layout()), "dvorak4tzx");
  ASSERT_EQ(app.remap('f'), "i");
  ASSERT_EQ(app.remap('Q'), ":");
  ASSERT(!app.dirty() && !s.device.connected());
  s.layouts();
  ASSERT_EQ(app.choiceIndex(), 2u);
  s.press(Button::Down);
  s.press(Button::Sleep);
  s.tick();
  ASSERT_EQ(s.device.mode(), M::Sleep);
  ASSERT_EQ(std::string(app.layout()), "dvorak4tzx");
  Workspace restored(s.docs);
  restored.configure(app.scheme(), app.layout());
  ASSERT_EQ(std::string(restored.layoutLabel()), "Dvorak (Mod)");
  ASSERT_EQ(restored.remap('f'), "i");
}

TEST(device, layout_change_keeps_chinese_preedit_and_file_selection) {
  X4 s;
  const auto& app = s.device.app();
  s.type("inihao shijie");
  s.layouts();
  s.press(Button::Down);
  s.press(Button::Down);
  s.press(Button::Confirm);
  ASSERT_EQ(app.editor()->text(), U"你好");
  ASSERT_EQ(app.editor()->composition().raw, "shijie");
  s.type(" ");
  ASSERT_EQ(app.editor()->text(), U"你好世界");
  s.tmp.put("other.txt", "another");
  s.press(Button::Left);
  s.press(Button::Down);
  ASSERT_EQ(app.page(), Page::Files);
  ASSERT_EQ(app.selected(), 1u);
  s.press(Button::Menu);
  for (int i = 0; i < 6; ++i) s.press(Button::Down);
  s.press(Button::Confirm);
  ASSERT_EQ(app.page(), Page::Layout);
  s.press(Button::Up);
  s.press(Button::Confirm);
  ASSERT_EQ(app.page(), Page::Files);
  ASSERT_EQ(app.selected(), 1u);
  ASSERT_EQ(std::string(app.layout()), "dvorak");
  ASSERT_EQ(s.tmp.get("draft.txt"), "你好世界");
}

TEST(device, switch_to_ziranma_without_losing_the_unmatched_preedit) {
  X4 s;
  const auto& app = s.device.app();
  s.type("ivswf");
  const auto& ime = app.editor()->composition();
  ASSERT_EQ(ime.raw, "vswf");
  ASSERT(ime.candidates.empty());
  const auto before = s.pixels;
  s.choose(MenuItem::Pinyin);
  ASSERT_EQ(app.page(), Page::Pinyin);
  ASSERT_EQ(app.choiceIndex(), 0u);
  s.press(Button::Down);
  s.tick();
  ASSERT_EQ(std::string_view(Workspace::kSchemes[app.choiceIndex()].id), "ziranma");
  ASSERT_EQ(std::string_view(app.scheme()), "full");
  ASSERT(ime.candidates.empty());
  s.press(Button::Back);
  ASSERT_EQ(app.page(), Page::Menu);
  s.press(Button::Back);
  s.tick();
  ASSERT_EQ(s.pixels, before);

  s.choose(MenuItem::Pinyin);
  s.press(Button::Right);
  s.press(Button::Confirm);
  s.tick();
  ASSERT_EQ(app.page(), Page::Editor);
  ASSERT_EQ(std::string_view(app.scheme()), "ziranma");
  ASSERT_EQ(std::string_view(app.layout()), "qwerty");
  ASSERT_EQ(ime.raw, "vswf");
  ASSERT_EQ(ime.caret, 4u);
  ASSERT(!app.dirty() && app.editor()->text().empty());
  ASSERT(!ime.candidates.empty());
  ASSERT_EQ(ime.candidates.front().text, "中文");
  // Both number badges sit under the caret, starting at x=76 on row one.
  for (int y : {103, 131}) ASSERT_EQ(s.pixels[y * (Screen::width / 8) + 10], 0u);
  s.type(" ");
  ASSERT_EQ(app.editor()->text(), U"中文");
  s.choose(MenuItem::Pinyin);
  ASSERT_EQ(app.choiceIndex(), 1u);
  s.press(Button::Up);
  s.press(Button::Sleep);
  s.tick();
  ASSERT_EQ(s.device.mode(), M::Sleep);
  ASSERT_EQ(s.tmp.get("draft.txt"), "中文");
  Workspace restored(s.docs);
  restored.configure(app.scheme(), app.layout());
  ASSERT_EQ(std::string_view(restored.scheme()), "ziranma");
}

TEST(device, physical_pairing_prioritizes_hid) {
  X4 s;
  s.press(Button::Right);
  ASSERT(BleKbd.isScanning());
  BleKbd.onScanResultIngest("01", "beacon", 0, 0, false, false);
  BleKbd.onScanResultIngest("02", "speaker", 0, 0, false, true);
  BleKbd.onScanResultIngest("03", "keyboard", 0, 0, true, true);
  BleKbd.stopScan();
  s.tick();
  s.press(Button::Confirm);
  ASSERT_EQ(radios.peer, "03");
  BleKbd.onPairingPasskey(12);
  s.tick();
  ASSERT_EQ(s.pixels[242 * 100 + 2], 0);  // passkey strip
  BleKbd.onLinkUp("03", "keyboard", 0);
  s.tick();
  ASSERT_EQ(s.pixels[242 * 100 + 2], 255);
  s.type("inihao ");
  ASSERT_EQ(s.device.app().editor()->text(), U"你好");
}

TEST(device, ordered_handoff_reloads_after_wifi) {
  X4 s;
  radios.delayedBleStops = radios.delayedWifiStops = 1;
  s.type("inihao ");
  s.sync();
  ASSERT_EQ(s.tmp.get("draft.txt"), "你好");
  ASSERT(!s.device.app().editor());
  s.tick();
  ASSERT_EQ(s.device.mode(), M::StoppingKeyboard);
  ASSERT(!radios.wifi);
  s.tick();
  ASSERT_EQ(s.device.mode(), M::Sharing);
  s.tmp.put("draft.txt", "hello again");
  s.press(Button::Back);
  s.tick();
  ASSERT(!radios.bt);
  ASSERT_EQ(s.device.mode(), M::StoppingWifi);
  s.tick();
  ASSERT_EQ(s.device.mode(), M::Writing);
  ASSERT_EQ(s.device.app().editor()->text(), U"hello again");
  ASSERT(radios.bt && !radios.wifi);
}

TEST(device, cancel_and_failed_start_and_timeout) {
  X4 s;
  s.sync();
  s.press(Button::Back);
  s.tick();
  ASSERT_EQ(s.device.mode(), M::Writing);
  radios.failWifiStart = true;
  s.sync();
  s.tick();
  ASSERT_EQ(s.device.mode(), M::StoppingWifi);
  s.tick();
  ASSERT_EQ(s.device.mode(), M::Writing);
  ASSERT(!s.device.app().notice().empty());
  radios.failWifiStart = false;
  s.sync();
  s.tick();
  s.now += 600000;
  s.tick();
  ASSERT_EQ(s.device.mode(), M::StoppingWifi);
  s.tick();
  ASSERT_EQ(s.device.mode(), M::Writing);
  ASSERT(radios.bt && !radios.wifi);
}

TEST(device, preedit_and_storage_error_block_sleep_and_sync) {
  X4 s;
  s.type("inihao shijie");
  s.press(Button::Sleep);
  s.tick();
  ASSERT_EQ(s.device.mode(), M::Writing);
  s.files.failWrite = true;
  s.type(" ");
  s.sync();
  s.tick();
  ASSERT_EQ(s.device.mode(), M::Writing);
  ASSERT(s.device.app().saveFailed());
  ASSERT_EQ(s.device.app().editor()->text(), U"你好世界");
  s.files.failWrite = false;
  s.press(Button::Sleep);
  s.tick();
  ASSERT_EQ(s.device.mode(), M::Sleep);
  ASSERT(!radios.bt && !radios.wifi);
  ASSERT_EQ(s.tmp.get("draft.txt"), "你好世界");
  s.device.sleepFailed();
  s.tick();
  ASSERT_EQ(s.device.mode(), M::Writing);
  ASSERT_EQ(s.device.app().editor()->text(), U"你好世界");
}

TEST(device, sleep_from_wifi_never_reopens_keyboard) {
  X4 s;
  s.sync();
  s.tick();
  s.press(Button::Sleep);
  s.tick();
  ASSERT_EQ(s.device.mode(), M::Sleep);
  ASSERT(!radios.bt && !radios.wifi);
}
}  // namespace writer
