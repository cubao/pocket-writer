#include "host_files.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <stdexcept>

namespace writer {
namespace fs = std::filesystem;

HostFiles::HostFiles(fs::path root) : root_(std::move(root)) {
  fs::create_directories(root_);
  if (!fs::is_directory(fs::symlink_status(root_))) throw std::runtime_error("Expected a real directory");
}

bool HostFiles::visit(const Visitor& visitor) {
  std::error_code ec;
  for (fs::directory_iterator it(root_, ec), end; it != end && !ec; it.increment(ec)) {
    if (fs::is_regular_file(it->symlink_status(ec))) {
      auto size = it->file_size(ec);
      if (ec || !visitor(it->path().filename().string(), size)) break;
    }
    if (ec) return false;
  }
  return !ec;
}

bool HostFiles::exists(const std::string& name) {
  std::error_code ec;
  return fs::exists(fs::symlink_status(root_ / name, ec));
}

Error HostFiles::stream(const std::string& name, const Receiver& receive) {
  int fd = open((root_ / name).c_str(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK);
  if (fd < 0) return errno == ENOENT ? Error::NotFound : Error::Io;
  struct stat st{};
  Error error = Error::Io;
  if (fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && st.st_size >= 0)
    error = static_cast<uint64_t>(st.st_size) <= kMaxBytes ? Error::Ok : Error::TooLarge;
  char chunk[512];
  size_t pos = 0, size = st.st_size;
  if (error == Error::Ok && !size) error = receive(0, {});
  while (error == Error::Ok && pos < size) {
    auto n = ::read(fd, chunk, std::min(size - pos, sizeof(chunk)));
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0) {
      error = Error::Io;
      break;
    }
    error = receive(size, {chunk, static_cast<size_t>(n)});
    pos += n;
  }
  if (error == Error::Ok && ::read(fd, chunk, 1) != 0) error = Error::Io;
  close(fd);
  return error;
}

bool HostFiles::create(const std::string& name, std::string_view bytes) {
  int fd = open((root_ / name).c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0600);
  if (fd < 0) return false;
  while (!bytes.empty()) {
    auto n = write(fd, bytes.data(), bytes.size());
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0) break;
    bytes.remove_prefix(static_cast<size_t>(n));
  }
  bool ok = bytes.empty() && fsync(fd) == 0;
  return close(fd) == 0 && ok;
}

bool HostFiles::move(const std::string& from, const std::string& to) {
  const auto a = root_ / from, b = root_ / to;
  std::error_code ec;
  if (!fs::is_regular_file(fs::symlink_status(a, ec))) return false;
  if (link(a.c_str(), b.c_str()) != 0) return false;
  if (unlink(a.c_str()) == 0) return true;
  unlink(b.c_str());
  return false;
}

bool HostFiles::remove(const std::string& name) {
  return unlink((root_ / name).c_str()) == 0;
}
}  // namespace writer
