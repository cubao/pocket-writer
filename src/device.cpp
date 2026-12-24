#include "device.h"

#include "keyboard.h"

namespace writer {
void Device::begin(const std::string& last, std::string_view scheme, std::string_view layout, size_t cursor) {
  app_.configure(scheme, layout);
  app_.start(last, cursor);
  if (!keyboard_.begin()) app_.notify("蓝牙启动失败，可从菜单重试");
}

void Device::handleAction() {
  const Action action = app_.takeAction();
  switch (action) {
    case Action::Keyboard:
      keyboard_.open();
      break;
    case Action::Sync:
    case Action::Sleep:
      // Workspace has finished the checked save and released its document.
      next_ = action;
      mode_ = Mode::StoppingKeyboard;
      break;
    case Action::Refresh:
      clean_ = true;
      break;
    case Action::None:
      break;
  }
  dirty_ = true;
}

void Device::key(const std::string& key, uint32_t now) {
  if (key.empty() || mode_ != Mode::Writing) return;
  if (keyboard_.visible())
    keyboard_.key(key);
  else
    app_.key(key, now);
  handleAction();
}

void Device::button(Button button, uint32_t now) {
  if (mode_ == Mode::Sharing) {
    if (button == Button::Back || button == Button::Sleep) {
      next_ = button == Button::Sleep ? Action::Sleep : Action::None;
      mode_ = Mode::StoppingWifi;
      dirty_ = true;
    }
    return;
  }
  if (mode_ == Mode::StoppingKeyboard && button == Button::Back) {
    next_ = Action::None;
    return;
  }
  if (mode_ != Mode::Writing) return;
  if (button == Button::Sleep) {
    app_.request(Action::Sleep);
    if (keyboard_.visible() && app_.page() != Page::Suspended) keyboard_.key("Escape");
    return handleAction();
  }
  const bool editing = !keyboard_.visible() && app_.page() == Page::Editor;
  switch (button) {
    case Button::Confirm:
      return key(editing ? "F1" : "Enter", now);
    case Button::Menu:
      return key("F1", now);
    case Button::Back:
      return key("Escape", now);
    case Button::Left:
      if (editing) return key(keyboard_.connected() ? "PageUp" : "Ctrl+O", now);
      return key(keyboard_.visible() || app_.prompt() ? "ArrowLeft" : "ArrowUp", now);
    case Button::Right:
      if (editing && !keyboard_.connected()) {
        app_.request(Action::Keyboard);
        return handleAction();
      }
      if (editing) return key("PageDown", now);
      return key(keyboard_.visible() || app_.prompt() ? "ArrowRight" : "ArrowDown", now);
    case Button::Up:
      return key(editing && !keyboard_.connected() ? "PageUp" : "ArrowUp", now);
    case Button::Down:
      return key(editing && !keyboard_.connected() ? "PageDown" : "ArrowDown", now);
    case Button::Sleep:
      break;
  }
}

void Device::resume() {
  mode_ = Mode::Writing;
  app_.resume();
  if (!keyboard_.begin())
    app_.notify("蓝牙启动失败，可从菜单重试");
  else if (failed_)
    app_.notify("Wi-Fi 热点启动失败，已返回写作");
  failed_ = false;
  dirty_ = clean_ = true;
}

void Device::sleepFailed() {
  resume();
  app_.notify("无法设置电源键唤醒，已取消休眠");
}

void Device::tick(uint32_t now) {
  switch (mode_) {
    case Mode::Writing: {
      if (keyboard_.tick(app_)) dirty_ = true;
      freeink::KeyEvent ev;
      // Drain the burst captured during the last waveform before redrawing.
      while (mode_ == Mode::Writing && BleKbd.popKey(ev)) key(editorKey(app_, ev), now);
      if (BleKbd.takeOverflow()) {
        app_.notify("键盘输入过快，可能漏字，请检查文稿");
        dirty_ = true;
      }
      if (app_.tick(now)) dirty_ = true;
      return;
    }
    case Mode::StoppingKeyboard:
      // An in-flight connection may take several ticks to release. Never
      // initialize Wi-Fi while NimBLE still owns its client or controller.
      if (!keyboard_.end()) return;
      if (next_ == Action::None) return resume();
      if (next_ == Action::Sleep) {
        mode_ = Mode::Sleep;
      } else if (hotspot_.begin()) {
        mode_ = Mode::Sharing;
      } else {
        failed_ = true;
        next_ = Action::None;
        mode_ = Mode::StoppingWifi;
      }
      dirty_ = true;
      return;
    case Mode::Sharing:
      if (hotspot_.poll(now)) dirty_ = true;
      if (hotspot_.idle(now)) {
        next_ = Action::None;
        mode_ = Mode::StoppingWifi;
        dirty_ = true;
      }
      return;
    case Mode::StoppingWifi:
      if (!hotspot_.end()) return;
      if (next_ != Action::Sleep) return resume();
      mode_ = Mode::Sleep;
      dirty_ = true;
      return;
    case Mode::Sleep:
      return;
  }
}

bool Device::paint(Screen& screen) {
  switch (mode_) {
    case Mode::Writing:
      if (keyboard_.visible())
        keyboard_.draw(screen);
      else
        screen.draw(app_, keyboard_.connected());
      break;
    case Mode::StoppingKeyboard:
      screen.begin("口袋写字机");
      screen.row(4, "正在关闭蓝牙…");
      screen.footer("", "返回 取消");
      break;
    case Mode::Sharing:
      hotspot_.draw(screen);
      break;
    case Mode::StoppingWifi:
      screen.begin("口袋写字机");
      screen.row(4, "正在关闭热点…");
      break;
    case Mode::Sleep:
      screen.begin("口袋写字机");
      screen.row(5, "文稿已保存。按电源键继续写作。");
      clean_ = true;
      break;
  }
  dirty_ = false;
  return std::exchange(clean_, false);
}
}  // namespace writer
