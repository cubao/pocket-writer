#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "editor/editor.h"

namespace writer {
constexpr size_t kMaxName = 80;
constexpr size_t kMaxFiles = 64;
constexpr size_t kMaxBytes = 4 * szvim::Editor::kMaxText + 3;

enum class Error { Ok, InvalidName, InvalidText, TooLarge, NotFound, Conflict, Full, Io, Memory };
const char* explain(Error error);
bool validName(std::string_view name);
std::string digest(std::string_view bytes);

struct Format {
  bool bom = false;
  bool crlf = false;
};
Error validate(std::string_view bytes, Format* format = nullptr);
szvim::Text unpack(std::string_view bytes, Format format, szvim::Text reuse = {});

struct FileInfo {
  std::string name;
  uint64_t size;
};

// The large, transient input buffer must not sit on the Arduino loop stack.
struct Buffer {
  std::unique_ptr<char[]> data;
  size_t size = 0, capacity = 0;
  Error allocate(uint64_t length);
  std::string_view view() const { return {data ? data.get() : "", size}; }
};

Error pack(szvim::View text, Format format, Buffer& target);

// All paths are single names relative to one dedicated directory. create()
// flushes and closes before success. Neither create() nor move() replaces.
class Files {
 public:
  using Visitor = std::function<bool(std::string_view, uint64_t)>;
  virtual ~Files() = default;
  virtual bool visit(const Visitor& visitor) = 0;
  virtual bool exists(const std::string& name) = 0;
  // Delivered in bounded chunks with a known total. Called once with an
  // empty view for a zero-length file. Any error stops the transfer.
  using Receiver = std::function<Error(size_t total, std::string_view chunk)>;
  virtual Error stream(const std::string& name, const Receiver& receive) = 0;
  Error read(const std::string& name, Buffer& bytes);
  Error version(const std::string& name, std::string& hash);
  virtual bool create(const std::string& name, std::string_view bytes) = 0;
  virtual bool move(const std::string& from, const std::string& to) = 0;
  virtual bool remove(const std::string& name) = 0;
  // After an interrupted rename two directory entries may refer to one
  // allocation. POSIX unlink is reference-counted. FAT needs explicit care.
  virtual bool discard(const std::string& extra, const std::string&) { return remove(extra); }
};

// Single owner, serialized by the main loop. No HTTP writers while editing.
class Documents {
 public:
  explicit Documents(Files& files) : files_(files) {}
  Error list(std::vector<FileInfo>& out);
  Error get(const std::string& name, Buffer& out);
  // A blank base means create-only. Replacements require the original byte digest.
  Error put(const std::string& name, std::string_view bytes, std::string_view base);
  Error rename(const std::string& name, const std::string& next, Buffer* scratch = nullptr);
  Error trash(const std::string& name, Buffer* scratch = nullptr);
  Error restore(const std::string& name, Buffer* scratch = nullptr);

 private:
  Files& files_;
  Error recover(const std::string& name);
  Error recoverCreation(const std::string& name);
  Error publish(const std::string& name, std::string_view bytes, bool replace);
  Error relocate(const std::string& from, const std::string& to, Buffer* scratch);
  Error canCreate(const std::string& name);
};
}  // namespace writer
