#include "KeyboardReports.h"

#include <cstring>

#include "HidKeymap.h"

namespace freeink {
void KeyboardMap::read(const uint8_t* map, size_t size) {
  parsed_ = false;
  std::memset(ids_, 0, sizeof(ids_));
  struct Globals {
    uint32_t page = 0;
    uint8_t id = 0;
  } state, stack[4];
  size_t depth = 0;
  bool input = false;
  if (!map) return;
  for (size_t pos = 0; pos < size;) {
    const auto tag = map[pos++];
    if (tag == 0xfe) return;
    const size_t n = (tag & 3) == 3 ? 4 : tag & 3;
    if (size - pos < n) return;
    uint32_t value = 0;
    for (size_t i = 0; i < n; ++i) value |= uint32_t(map[pos++]) << (8 * i);
    switch (tag & 0xfc) {
      case 0x04:
        state.page = value;
        break;  // Usage Page
      case 0x84:
        state.id = value;
        break;  // Report ID
      case 0xa4:
        if (depth == 4) return;
        stack[depth++] = state;
        break;
      case 0xb4:
        if (!depth) return;
        state = stack[--depth];
        break;
      case 0x80:  // Input, ignoring constant padding
        input = true;
        if (state.page == 7 && !(value & 1)) ids_[state.id / 8] |= 1u << (state.id % 8);
        break;
    }
  }
  parsed_ = input && !depth;
}

namespace {
KeyEvent event(uint8_t usage, uint8_t mods) {
  KeyEvent key;
  key.keycode = usage;
  key.mods = mods;
  hidTranslate(usage, mods, key.ch, key.special);
  return key;
}
}  // namespace

void KeyboardReports::release() {
  std::memset(down_, 0, sizeof(down_));
  held_ = tap_ = 0;
}

void KeyboardReports::push(KeyEvent key) {
  if (count_ == capacity) {
    overflow_ = true;
    return;
  }
  queue_[(head_ + count_) % capacity] = key;
  ++count_;
}

bool KeyboardReports::takeOverflow() {
  bool lost = overflow_;
  overflow_ = false;
  return lost;
}

void KeyboardReports::feed(const uint8_t* data, size_t n, uint32_t now) {
  if (!data || n < 7 || n > 9) return;
  if (n == 9) {
    ++data;  // Leading report ID on some devices.
    --n;
  }
  if (n == 8 && data[1]) return;
  const uint8_t mods = data[0];
  const uint8_t* keys = data + n - 6;
  // The HID rollover/error frame is not a release. Keep the last valid set.
  for (int i = 0; i < 6; ++i) {
    if (keys[i] && keys[i] <= 3) {
      held_ = tap_ = 0;
      overflow_ = true;
      return;
    }
  }
  size_t count = 0;
  uint8_t usage = 0;
  bool wasDown = false;
  for (int i = 0; i < 6; ++i) {
    if (down_[i]) wasDown = true;
    if (!keys[i] || std::memchr(keys, keys[i], i)) continue;
    ++count;
    usage = keys[i];
    if (!std::memchr(down_, usage, 6)) push(event(usage, mods));
  }
  // A solitary Shift or Ctrl tap toggles the input language. Once used as a
  // chord, it cannot re-arm until every modifier has been released.
  if (!mods) {
    if (!count && !wasDown && tap_ && tap_ != 0xff && now - tapped_ < 400) push(event(0x3b, 0));  // F2
    tap_ = 0;
  } else if (count || wasDown || (mods != 1 && mods != 2 && mods != 16 && mods != 32) ||
             (tap_ && tap_ != mods)) {
    tap_ = 0xff;
  } else if (!tap_) {
    tap_ = mods;
    tapped_ = now;
  }
  std::memcpy(down_, keys, 6);

  if (mods || count != 1 || !(usage == 0x2a || (usage >= 0x4f && usage <= 0x52))) {
    held_ = 0;
  } else if (held_ != usage) {
    held_ = usage;
    repeated_ = since_ = now;
  }
}

bool KeyboardReports::pop(KeyEvent& out, uint32_t now) {
  if (count_) {
    out = queue_[head_];
    head_ = (head_ + 1) % capacity;
    --count_;
    return true;
  }
  if (!held_ || now - since_ < 420 || now - repeated_ < 65) return false;
  // A lost release must never erase an entire document.
  if (now - since_ > 2500) {
    held_ = 0;
    return false;
  }
  out = event(held_, 0);
  repeated_ = now;
  return true;
}
}  // namespace freeink
