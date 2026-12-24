#include "sd_files.h"

#include <SDCardManager.h>

#include "x4_panel.h"

namespace writer {
namespace {
constexpr char root[] = "/Writer";

std::string path(const std::string& name) {
  return std::string(root) + "/" + name;
}
}  // namespace

bool SdFiles::begin() {
  panel::finish();
  return SdMan.begin() && SdMan.ensureDirectoryExists(root);
}

bool SdFiles::visit(const Visitor& visitor) {
  panel::finish();
  auto dir = SdMan.open(root);
  if (!dir || !dir.isDir()) return false;
  for (;;) {
    FsFile file;
    if (!file.openNext(&dir, O_RDONLY)) return !dir.getError();
    if (!file.isFile()) continue;
    // One extra UTF-8 character past the longest internal suffix prevents
    // accidentally treating a truncated, longer name as a writer file.
    char name[kMaxName + 16]{};
    size_t length = file.getName(name, sizeof(name));
    if (!length || file.getError()) return false;
    if (!visitor({name, length}, file.fileSize())) return true;
  }
}

bool SdFiles::exists(const std::string& name) {
  panel::finish();
  return SdMan.exists(path(name).c_str());
}

Error SdFiles::read(const std::string& name, Buffer& bytes) {
  panel::finish();
  auto file = SdMan.open(path(name).c_str());
  if (!file) return exists(name) ? Error::Io : Error::NotFound;
  if (!file.isFile()) return Error::Io;
  if (auto e = bytes.allocate(file.fileSize()); e != Error::Ok) return e;
  size_t pos = 0;
  while (pos < bytes.size) {
    int n = file.read(bytes.data.get() + pos, bytes.size - pos);
    if (n <= 0) return Error::Io;
    pos += static_cast<size_t>(n);
  }
  return file.getError() ? Error::Io : Error::Ok;
}

bool SdFiles::create(const std::string& name, std::string_view bytes) {
  panel::finish();
  auto file = SdMan.open(path(name).c_str(), O_WRONLY | O_CREAT | O_EXCL);
  if (!file) return false;
  while (!bytes.empty()) {
    size_t n = file.write(bytes.data(), bytes.size());
    if (!n || n > bytes.size() || file.getWriteError()) return false;
    bytes.remove_prefix(n);
  }
  return file.sync() && !file.getWriteError() && file.close();
}

bool SdFiles::move(const std::string& from, const std::string& to) {
  panel::finish();
  if (exists(to)) return false;
  auto file = SdMan.open(path(from).c_str());
  return file && file.isFile() && file.rename(path(to).c_str());
}

bool SdFiles::remove(const std::string& name) {
  panel::finish();
  return SdMan.remove(path(name).c_str());
}
}  // namespace writer
