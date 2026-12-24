#pragma once

#include "BleKeyboardHost.h"

namespace freeink {
// On composite devices subscribe only to reports with Keyboard/Keypad
// inputs. Fall back to length checks if the report map is unavailable.
class KeyboardMap {
 public:
  void read(const uint8_t* map, size_t size);
  bool accepts(uint8_t id) const { return !parsed_ || (ids_[id / 8] & (1u << (id % 8))); }

 private:
  uint8_t ids_[32]{};
  bool parsed_ = false;
};

// Serialized by BleKeyboardHost's spinlock. Neither feed nor pop allocates.
class KeyboardReports {
 public:
  static constexpr size_t capacity = 96;
  void feed(const uint8_t* data, size_t n, uint32_t now);
  void release();
  bool pop(KeyEvent& out, uint32_t now);
  bool takeOverflow();

 private:
  void push(KeyEvent key);
  KeyEvent queue_[capacity]{};
  size_t head_ = 0, count_ = 0;
  bool overflow_ = false;
  uint8_t down_[6]{}, tap_ = 0, held_ = 0;
  uint32_t tapped_ = 0, since_ = 0, repeated_ = 0;
};
}  // namespace freeink
