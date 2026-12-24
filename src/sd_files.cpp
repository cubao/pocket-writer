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
    // getName8() returns zero if the UTF-8 name cannot fit. Let long
    // unrelated FAT names pass through so one file cannot hide all drafts.
    char name[255 * 3 + 1]{};
    size_t length = file.getName(name, sizeof(name));
    if (file.getError()) return false;
    if (!length || length > kMaxName + sizeof(".pw-trash.pw-add") - 1) continue;
    if (!visitor({name, length}, file.fileSize())) return true;
  }
}

bool SdFiles::exists(const std::string& name) {
  panel::finish();
  return SdMan.exists(path(name).c_str());
}

Error SdFiles::stream(const std::string& name, const Receiver& receive) {
  panel::finish();
  auto file = SdMan.open(path(name).c_str());
  if (!file) return exists(name) ? Error::Io : Error::NotFound;
  if (!file.isFile()) return Error::Io;
  if (file.fileSize() > kMaxBytes) return Error::TooLarge;
  const size_t size = file.fileSize();
  if (!size) return file.getError() ? Error::Io : receive(0, {});
  char chunk[512];
  for (size_t pos = 0; pos < size;) {
    int n = file.read(chunk, std::min(size - pos, sizeof(chunk)));
    if (n <= 0) return Error::Io;
    if (auto e = receive(size, {chunk, static_cast<size_t>(n)}); e != Error::Ok) return e;
    pos += n;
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

bool SdFiles::discard(const std::string& extra, const std::string& keep) {
  panel::finish();
  auto live = SdMan.open(path(keep).c_str());
  auto temp = SdMan.open(path(extra).c_str(), O_RDWR);
  if (!live || !temp || !live.isFile() || !temp.isFile()) return false;
  if (live.firstCluster() && live.firstCluster() == temp.firstCluster()) return temp.removeRenameAlias(live);
  return temp.remove();
}
}  // namespace writer
