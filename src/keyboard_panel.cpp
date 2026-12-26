#include "keyboard_panel.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace writer {
const char* KeyboardPanel::Peer::address() const {
  return saved ? BleKbd.paired(index).addr : BleKbd.device(index).addr;
}
const char* KeyboardPanel::Peer::name() const {
  return saved ? BleKbd.paired(index).name : BleKbd.device(index).name;
}

bool KeyboardPanel::begin() {
  page_ = State::Closed;
  linked_ = false;
  if (!BleKbd.begin("Pocket Writer")) return false;
  BleKbd.armBondedReconnect(freeink::PickPolicy::First, nullptr);
  return true;
}

bool KeyboardPanel::end() {
  page_ = State::Closed;
  linked_ = false;
  code_.clear();
  return BleKbd.end(10);
}

void KeyboardPanel::close() {
  if (page_ == State::Scanning) BleKbd.stopScan();
  if (page_ == State::Linking) BleKbd.disconnect();
  page_ = State::Closed;
  code_.clear();
  forget_.clear();
  if (BleKbd.isRunning() && !BleKbd.isConnected() && !BleKbd.isConnecting())
    BleKbd.armBondedReconnect(freeink::PickPolicy::First, nullptr);
}

void KeyboardPanel::fail(std::string message) {
  page_ = State::Failed;
  error_ = std::move(message);
  code_.clear();
}

void KeyboardPanel::open() {
  if (!BleKbd.isRunning() && !begin()) return fail("蓝牙启动失败");
  if (BleKbd.isConnected()) {
    target_ = BleKbd.connectedAddr();
    page_ = State::Linked;
  } else if (BleKbd.isConnecting()) {
    page_ = State::Linking;
  } else {
    scan();
  }
}

void KeyboardPanel::scan() {
  if (!BleKbd.isRunning() && !begin()) return fail("蓝牙启动失败");
  BleKbd.disconnect();  // Pause background reconnect during manual discovery.
  if (BleKbd.isConnected() || BleKbd.isConnecting()) {
    page_ = State::Disconnecting;
    return;
  }
  if (!forget_.empty()) {
    BleKbd.forget(forget_.c_str());
    forget_.clear();
  }
  if (BleKbd.isScanning()) BleKbd.stopScan();
  target_.clear();
  code_.clear();
  page_ = State::Scanning;
  BleKbd.startScan(5500);
}

void KeyboardPanel::collect() {
  selected_ = count_ = 0;
  // The scan has stopped. Indices remain stable until the next scan or link.
  for (uint8_t i = 0; i < BleKbd.pairedCount(); ++i) peers_[count_++] = {i, true};
  for (bool hid : {true, false}) {
    for (uint8_t i = 0; i < BleKbd.deviceCount(); ++i) {
      const auto& device = BleKbd.device(i);
      if (!device.connectable || device.hid != hid) continue;
      auto duplicate = [&](const Peer& p) { return !std::strcmp(device.addr, p.address()); };
      if (std::none_of(peers_, peers_ + count_, duplicate)) peers_[count_++] = {i, false};
    }
  }
  page_ = State::List;
}

bool KeyboardPanel::tick(Workspace& app) {
  if (!BleKbd.isRunning()) return false;
  BleKbd.poll();
  bool changed = false;
  uint32_t code;
  if (BleKbd.takePairingPasskey(code) && BleKbd.isConnecting()) {
    char digits[7];
    std::snprintf(digits, sizeof(digits), "%06u", unsigned(code % 1000000));
    code_ = digits;
    page_ = State::Linking;
    changed = true;
  }
  char reason[48];
  if (BleKbd.takeConnectFailure(reason, sizeof(reason)) && page_ == State::Linking) {
    BleKbd.disconnect();
    fail(reason);
    changed = true;
  }
  if (linked_ != BleKbd.isConnected()) {
    linked_ = BleKbd.isConnected();
    if (linked_) {
      BleKbd.releaseScanResults();
      page_ = State::Closed;
      code_.clear();
      app.notify("蓝牙键盘已连接");
    } else if (page_ == State::Linked) {
      fail("键盘已断开");
    }
    changed = true;
  }
  if (page_ == State::Disconnecting && !BleKbd.isConnected() && !BleKbd.isConnecting()) {
    scan();
    changed = true;
  }
  if (page_ == State::Scanning && !BleKbd.isScanning()) {
    collect();
    changed = true;
  }
  return changed;
}

void KeyboardPanel::key(const std::string& key) {
  const bool accept = key == "Enter";
  const bool back = key == "Escape" || key == "F1";
  if (page_ == State::Forget) {
    if (back) {
      forget_.clear();
      page_ = linked_ ? State::Linked : State::List;
    } else if (accept) {
      scan();
    }
    return;
  }
  if (back) return close();
  if (page_ == State::Failed) {
    if (accept || key == "ArrowRight") scan();
    return;
  }
  if (page_ == State::Scanning && accept) {
    BleKbd.stopScan();
    collect();
    return;
  }
  if (page_ != State::List && page_ != State::Linked) return;
  if (key == "ArrowRight") return scan();
  if (key == "ArrowLeft" && (linked_ || (count_ && peers_[selected_].saved))) {
    forget_ = linked_ ? target_ : peers_[selected_].address();
    page_ = State::Forget;
    return;
  }
  if (page_ == State::Linked) {
    if (accept) close();
    return;
  }
  if (selected_ && (key == "ArrowUp" || key == "k")) --selected_;
  if (selected_ + 1 < count_ && (key == "ArrowDown" || key == "j")) ++selected_;
  if (!accept) return;
  if (!count_) return scan();
  target_ = peers_[selected_].address();
  if (!BleKbd.connect(target_.c_str())) return fail("连接失败，请重试");
  page_ = State::Linking;
}

void KeyboardPanel::draw(Screen& screen) const {
  screen.begin("蓝牙键盘", linked_ ? "已连接" : "BLE HID");
  switch (page_) {
    case State::Scanning:
      screen.row(3, "正在查找附近的键盘…");
      screen.row(5, "请将键盘切换到蓝牙配对模式。");
      screen.row(7, "仅支持低功耗蓝牙键盘，经典蓝牙键盘不会出现在列表中。");
      return screen.footer("约 6 秒后显示结果", "确认 提前结束扫描    返回 取消");
    case State::List: {
      const size_t start = selected_ / kRows * kRows;
      if (!count_) screen.row(2, "未找到键盘，检查配对模式后按确认重试");
      for (size_t i = start; i < std::min(count_, start + kRows); ++i) {
        const auto& p = peers_[i];
        const char* kind = p.saved ? "已配对" : BleKbd.device(p.index).hid ? "HID" : "其他";
        screen.row(i - start, p.name(), i == selected_, std::string(kind) + "  " + p.address());
      }
      return screen.footer(
          "上下选择   确认 连接   右键 重新扫描   返回 取消",
          count_ && peers_[selected_].saved ? "左键 忘记已配对的键盘" : "请选择支持 BLE HID 的键盘");
    }
    case State::Linking:
      screen.row(1, code_.empty() ? "正在连接键盘…" : "正在配对");
      screen.row(3, target_);
      if (!code_.empty()) {
        screen.row(5, "在蓝牙键盘上输入以下六位数字，再按回车");
        screen.row(7, "    " + code_, true);
      }
      return screen.footer("", "返回 取消连接");
    case State::Linked:
      screen.row(2, BleKbd.connectedName());
      screen.row(4, target_);
      return screen.footer("右键 更换键盘    左键 忘记配对", "确认 / 返回 继续写作");
    case State::Forget:
      screen.row(3, "忘记这台键盘的配对记录？");
      screen.row(5, forget_, true);
      return screen.footer("", "确认 忘记并重新扫描    返回 取消");
    case State::Disconnecting:
      return screen.row(3, "正在断开原来的连接…");
    case State::Failed:
      screen.row(3, "未能连接蓝牙键盘");
      screen.row(5, error_);
      return screen.footer("请检查键盘的配对模式，必要时在两端忘记配对", "确认 重新扫描    返回 取消");
    case State::Closed:
      return;
  }
}
}  // namespace writer
