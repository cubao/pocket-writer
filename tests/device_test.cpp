#include "device.h"

#include <KeyboardReports.h>

#include <array>
#include <cstring>

#include "fixtures.h"
#include "test_framework.h"

// Replace only radio I/O. These tests run the firmware's actual button,
// pairing, editor, autosave, screen and mode-transition code.
namespace {
struct Radios {
  int delayedBleStops = 0, delayedWifiStops = 0;
  bool wifi = false, bt = false, failWifiStart = false;
  std::string peer;
  freeink::KeyboardReports reports;
} radios;
}  // namespace

namespace freeink {
BleKeyboardHost& BleKeyboardHost::getInstance() {
  static BleKeyboardHost instance;
  return instance;
}
bool BleKeyboardHost::begin(const char*) {
  ASSERT(!radios.wifi);
  begun_ = radios.bt = true;
  connected_ = false;
  connecting_ = false;
  scanning_ = false;
  pairingPasskeyReady_ = false;
  deviceCount_ = bondCount_ = 0;
  return true;
}
bool BleKeyboardHost::end(uint32_t) {
  if (radios.delayedBleStops-- > 0) return false;
  begun_ = radios.bt = false;
  connected_ = false;
  return true;
}
void BleKeyboardHost::poll() {
}
bool BleKeyboardHost::popKey(KeyEvent& out) {
  return radios.reports.pop(out, 0);
}
bool BleKeyboardHost::takeOverflow() {
  return radios.reports.takeOverflow();
}
bool BleKeyboardHost::armBondedReconnect(PickPolicy, const char*) {
  return true;
}
void BleKeyboardHost::startScan(uint32_t) {
  scanning_ = true;
}
void BleKeyboardHost::stopScan() {
  scanning_ = false;
}
bool BleKeyboardHost::connect(const char* addr) {
  radios.peer = addr;
  connecting_ = true;
  return true;
}
void BleKeyboardHost::disconnect() {
  connected_ = false;
  connecting_ = false;
}
void BleKeyboardHost::forget(const char*) {
}
void BleKeyboardHost::releaseScanResults() {
  deviceCount_ = 0;
}
const DiscoveredDevice& BleKeyboardHost::device(uint8_t i) const {
  return devices_[i];
}
const PairedHidDevice& BleKeyboardHost::paired(uint8_t i) const {
  return bonds_[i];
}
bool BleKeyboardHost::takeConnectFailure(char*, size_t) {
  return false;
}
bool BleKeyboardHost::takePairingPasskey(uint32_t& out) {
  if (!pairingPasskeyReady_) return false;
  out = pairingPasskey_;
  pairingPasskeyReady_ = false;
  return true;
}
void BleKeyboardHost::onPairingPasskey(uint32_t code) {
  pairingPasskey_ = code;
  pairingPasskeyReady_ = true;
}
void BleKeyboardHost::onScanResultIngest(const char* addr, const char* name, int, uint8_t, bool hid,
                                         bool can) {
  auto& d = devices_[deviceCount_++];
  d.hid = hid;
  d.connectable = can;
  std::snprintf(d.name, sizeof(d.name), "%s", name);
  std::snprintf(d.addr, sizeof(d.addr), "%s", addr);
}
void BleKeyboardHost::onLinkUp(const char* addr, const char*, uint8_t) {
  std::snprintf(connAddr_, sizeof(connAddr_), "%s", addr);
  connecting_ = false;
  connected_ = true;
}
}  // namespace freeink

namespace writer {
bool Hotspot::begin() {
  ASSERT(!radios.bt);
  radios.wifi = true;
  return !radios.failWifiStart;
}
bool Hotspot::end() {
  if (radios.delayedWifiStops-- > 0) return false;
  radios.wifi = false;
  return true;
}
bool Hotspot::poll(uint32_t) {
  return false;
}
void Hotspot::draw(Screen& s) const {
  s.begin("Wi-Fi");
}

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
