#pragma once

#include "hotspot.h"
#include "keyboard_panel.h"

namespace writer {
enum class Button { Back, Confirm, Left, Right, Up, Down, Menu, Sleep };

// Platform-neutral front panel and radio transitions. Only this controller
// can release the editor, stop BLE and give the card to the HTTP server.
class Device {
 public:
  enum class Mode { Writing, StoppingKeyboard, Sharing, StoppingWifi, Sleep };
  explicit Device(Documents& docs) : app_(docs), hotspot_(docs) {}
  void begin(const std::string& last, std::string_view scheme, std::string_view layout, size_t cursor = 0);
  void button(Button key, uint32_t now);
  void tick(uint32_t now);
  bool paint(Screen& screen);  // returns true for a cleaning refresh
  bool changed() const { return dirty_; }
  bool connected() const { return keyboard_.connected(); }
  Mode mode() const { return mode_; }
  const Workspace& app() const { return app_; }
  void sleepFailed();

 private:
  void key(const std::string& key, uint32_t now);
  void handleAction();
  void resume();

  Workspace app_;
  Hotspot hotspot_;
  KeyboardPanel keyboard_;
  Mode mode_ = Mode::Writing;
  Action next_ = Action::None;
  bool dirty_ = true, clean_ = true, failed_ = false;
};
}  // namespace writer
