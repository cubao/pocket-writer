#pragma once

// Match the FreeInk manager's SPI-facing methods. The only substitute is
// the backing block device. FsVolume, FsFile and both FATs are real SdFat.
#include <FsLib/FsLib.h>

struct CardManager {
  FsVolume vol;
  bool mounted = false;
  bool begin() { return mounted; }
  bool ensureDirectoryExists(const char* path) {
    if (!vol.exists(path)) return vol.mkdir(path);
    auto directory = vol.open(path);
    return directory && directory.isDirectory();
  }
  FsFile open(const char* path, oflag_t mode = O_RDONLY) { return vol.open(path, mode); }
  bool exists(const char* path) { return vol.exists(path); }
  bool remove(const char* path) { return vol.remove(path); }
};
extern CardManager SdMan;
