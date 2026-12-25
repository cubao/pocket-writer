#pragma once

#include <cstdint>

inline unsigned now = 0;
inline void delay(unsigned ms) {
  now += ms;
}

struct InputManager {
  static constexpr uint8_t BTN_BACK = 0, BTN_CONFIRM = 1, BTN_UP = 4, BTN_POWER = 6;
  uint8_t pressed = (1 << BTN_BACK) | (1 << BTN_UP);
  unsigned release = 2000;
  uint8_t after = 0;
  uint8_t getState() { return now < release ? pressed : after; }
  uint8_t previous = 0, edges = 0;
  bool pending = false;
  void update() {
    if (pending) return;
    edges = getState() & ~previous;
    previous = getState();
  }
  bool isDebouncePending() const { return pending; }
  bool wasPressed(uint8_t button) const { return edges & (1u << button); }
};
