#include "keyboard.h"

namespace writer {
std::string editorKey(const Workspace& app, const freeink::KeyEvent& key) {
  using K = freeink::SpecialKey;
  if (!key.pressed || (key.mods & 0xcc)) return {};  // Alt or GUI
  if (key.mods & 0x11) {
    switch (key.keycode) {
      case 0x06:
        return "Ctrl+C";
      case 0x12:
        return "Ctrl+O";
      case 0x16:
        return "Ctrl+S";
      case 0x19:
        return "Ctrl+V";
      case 0x2c:
        return "F2";
      case 0x2f:
        return "Ctrl+[";
      default:
        return {};
    }
  }
  if (key.keycode == 0x3a) return "F1";
  if (key.keycode == 0x3b) return "F2";
  switch (key.special) {
    case K::Enter:
      return "Enter";
    case K::Backspace:
      return "Backspace";
    case K::Tab:
      return "Tab";
    case K::Escape:
      return "Escape";
    case K::Delete:
      return "Delete";
    case K::Left:
      return "ArrowLeft";
    case K::Right:
      return "ArrowRight";
    case K::Up:
      return "ArrowUp";
    case K::Down:
      return "ArrowDown";
    case K::Home:
      return "Home";
    case K::End:
      return "End";
    case K::PageUp:
      return "PageUp";
    case K::PageDown:
      return "PageDown";
    case K::None:
      return app.remap(key.ch);
  }
  return {};
}
}  // namespace writer
