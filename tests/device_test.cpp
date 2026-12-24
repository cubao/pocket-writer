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

  X4() {
    radios = {};
    device.begin({}, "full", "qwerty");
    ASSERT(device.paint(frame));
    ASSERT(!device.changed());
  }
  void tick() {
    device.tick(now++);
    if (device.changed()) device.paint(frame);
  }
  void press(Button b) { device.button(b, now++); }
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
