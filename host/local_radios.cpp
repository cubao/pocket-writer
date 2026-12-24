#include "local_radios.h"

#include <cstdio>
#include <random>
#include <stdexcept>

#include "hotspot.h"

namespace writer::host {
LocalRadios radios;
std::string randomToken() {
  std::random_device random;
  std::string token;
  for (int i = 0; i < 12; ++i) token += "ABCDEFGHJKLMNPQRSTUVWXYZ23456789"[random() % 32];
  return token;
}
}  // namespace writer::host

using writer::host::radios;

namespace freeink {
BleKeyboardHost& BleKeyboardHost::getInstance() {
  static BleKeyboardHost instance;
  return instance;
}
bool BleKeyboardHost::begin(const char*) {
  if (radios.wifi) throw std::logic_error("Wi-Fi still active at BLE startup");
  begun_ = radios.bt = true;
  connected_ = false;
  connecting_ = false;
  scanning_ = false;
  pairingPasskeyReady_ = false;
  deviceCount_ = bondCount_ = 0;
  radios.reports = {};
  if (radios.desktop) onLinkUp("02:00:00:00:00:01", "Desktop Keyboard", 0);
  return true;
}
bool BleKeyboardHost::end(uint32_t) {
  if (radios.delayedBleStops > 0) {
    --radios.delayedBleStops;
    return false;
  }
  begun_ = radios.bt = false;
  connected_ = false;
  return true;
}
void BleKeyboardHost::poll() {
  if (radios.desktop && connecting_) onLinkUp(radios.peer.c_str(), "Desktop Keyboard", 0);
}
bool BleKeyboardHost::popKey(KeyEvent& out) {
  return radios.reports.pop(out, radios.now);
}
bool BleKeyboardHost::takeOverflow() {
  return radios.reports.takeOverflow();
}
bool BleKeyboardHost::armBondedReconnect(PickPolicy, const char*) {
  return true;
}
void BleKeyboardHost::startScan(uint32_t) {
  deviceCount_ = 0;
  scanning_ = true;
  if (radios.desktop) {
    onScanResultIngest("02:00:00:00:00:01", "Desktop Keyboard", -45, 0, true, true);
    stopScan();
  }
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
  if (deviceCount_ >= kMaxDiscovered) return;
  auto& d = devices_[deviceCount_++];
  d.hid = hid;
  d.connectable = can;
  std::snprintf(d.name, sizeof(d.name), "%s", name);
  std::snprintf(d.addr, sizeof(d.addr), "%s", addr);
}
void BleKeyboardHost::onLinkUp(const char* addr, const char* name, uint8_t) {
  std::snprintf(connAddr_, sizeof(connAddr_), "%s", addr);
  std::snprintf(connName_, sizeof(connName_), "%s", name);
  connecting_ = false;
  connected_ = true;
}
}  // namespace freeink


namespace writer {
bool Hotspot::begin() {
  if (radios.bt) throw std::logic_error("BLE still active at Wi-Fi startup");
  radios.wifi = true;
  if (radios.failWifiStart) return false;
  token_ = host::randomToken();
  if (!server_.start(0, token_, radios.now)) return false;
  url_ = "http://127.0.0.1:" + std::to_string(server_.port());
  shown_ = 0;
  return true;
}
bool Hotspot::end() {
  if (radios.delayedWifiStops > 0) {
    --radios.delayedWifiStops;
    return false;
  }
  server_.stop();
  token_.clear();
  radios.wifi = false;
  return true;
}
bool Hotspot::poll(uint32_t now) {
  server_.poll(now);
  const size_t count = server_.downloads() + server_.uploads();
  if (count == shown_) return false;
  shown_ = count;
  return true;
}
void Hotspot::draw(Screen& screen) const {
  screen.begin("本机同步", "X4 模拟器");
  screen.row(1, "请在本机浏览器中打开下方地址");
  screen.row(3, "访问地址    " + url_);
  screen.row(5, "同步码      " + token_, true);
  screen.row(7, "已读取 " + std::to_string(server_.downloads()) + " 篇    已上传 " +
                    std::to_string(server_.uploads()) + " 篇");
  screen.row(9, "也可以把访问地址传给 sync.py 的 --url 选项。");
  screen.footer("模拟器只监听本机，10 分钟无操作自动退出同步", "传输结束后按 Esc 返回编辑器");
}
}  // namespace writer
