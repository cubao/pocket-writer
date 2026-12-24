#pragma once
// SdFat's no-Arduino PrintBasic still declares overloads for this opaque type.
class __FlashStringHelper;

// SdFat uses millis() to seed short-name aliases for long FAT filenames.
inline unsigned long millis() {
  static unsigned long time = 1;
  return time++;
}
