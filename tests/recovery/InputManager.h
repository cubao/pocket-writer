#pragma once

#include <cstdint>

inline unsigned now = 0;
inline void delay(unsigned ms) {
  now += ms;
}

struct InputManager {
  static constexpr uint8_t BTN_BACK = 0, BTN_UP = 4, BTN_POWER = 6;
  uint8_t pressed = (1 << BTN_BACK) | (1 << BTN_UP);
  unsigned release = 2000;
  uint8_t after = 0;
  uint8_t getState() { return now < release ? pressed : after; }
};
