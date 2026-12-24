#include "storage.h"

#include <algorithm>
#include <cstring>
#include <new>

#ifdef ARDUINO
#include <mbedtls/sha256.h>
#elif defined(__APPLE__)
#include <CommonCrypto/CommonDigest.h>
#else
#include <openssl/evp.h>
#endif

namespace writer {
namespace {
constexpr std::string_view kBackup = ".pw-old";
constexpr std::string_view kStage = ".pw-new";
constexpr std::string_view kCreate = ".pw-add";
static_assert(kBackup.size() == kStage.size() && kBackup.size() == kCreate.size());
constexpr const char* kTrash = ".pw-trash";

bool ends(std::string_view name, std::string_view suffix) {
  return name.size() >= suffix.size() && name.substr(name.size() - suffix.size()) == suffix;
}

std::string lower(std::string_view value) {
  std::string result(value);
  for (char& c : result)
    if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
  return result;
}
}  // namespace

const char* explain(Error e) {
  switch (e) {
    case Error::Ok:
      return "完成";
    case Error::InvalidName:
      return "文件名无效，请用 .txt 或 .md";
    case Error::InvalidText:
      return "需要 UTF-8 纯文本和统一的换行符";
    case Error::TooLarge:
      return "文稿超过编辑上限";
    case Error::NotFound:
      return "找不到文稿";
    case Error::Conflict:
      return "同名或内容已变，请另存";
    case Error::Full:
      return "文稿目录已满";
    case Error::Memory:
      return "内存不足";
    case Error::Io:
      return "读写失败，请检查存储卡";
  }
  return "未知错误";
}

bool validName(std::string_view name) {
  if (name.empty() || name.size() > kMaxName || name.front() == '.' || name.front() == ' ') return false;
  if (name.find_first_of("/\\:*?\"<>|~") != std::string_view::npos) return false;
  auto key = lower(name);
  if (!ends(key, ".txt") && !ends(key, ".md")) return false;
  if (key[key.rfind('.') - 1] == ' ' || key.find("..") != std::string::npos) return false;
  auto stem = key.substr(0, key.find('.'));
  if (stem == "aux" || stem == "prn" || stem == "con" || stem == "nul") return false;
  if (stem.size() == 4 && (stem.substr(0, 3) == "com" || stem.substr(0, 3) == "lpt") && stem.back() >= '0' &&
      stem.back() <= '9')
    return false;
  return szvim::VisitUtf8(name, [](char32_t c) {
    return c >= 32 && !(c >= 127 && c <= 159) && !(c >= 0x2028 && c <= 0x202e) &&
           !(c >= 0x2066 && c <= 0x2069) && c != 0xfeff && c <= 0xffff;
  });
}

namespace {
class Hash {
#ifdef ARDUINO
  mbedtls_sha256_context context_{};

 public:
  Hash() { mbedtls_sha256_init(&context_); }
  ~Hash() { mbedtls_sha256_free(&context_); }
  bool begin() { return !mbedtls_sha256_starts(&context_, 0); }
  bool update(const unsigned char* bytes, size_t len) {
    return !mbedtls_sha256_update(&context_, bytes, len);
  }
  bool finish(unsigned char* out) { return !mbedtls_sha256_finish(&context_, out); }
#elif defined(__APPLE__)
  CC_SHA256_CTX context_{};

 public:
  bool begin() { return CC_SHA256_Init(&context_); }
  bool update(const unsigned char* bytes, size_t len) {
    return CC_SHA256_Update(&context_, bytes, static_cast<CC_LONG>(len));
  }
  bool finish(unsigned char* out) { return CC_SHA256_Final(out, &context_); }
#else
  EVP_MD_CTX* context_ = EVP_MD_CTX_new();

 public:
  ~Hash() { EVP_MD_CTX_free(context_); }
  bool begin() { return context_ && EVP_DigestInit_ex(context_, EVP_sha256(), nullptr) == 1; }
  bool update(const unsigned char* bytes, size_t len) { return EVP_DigestUpdate(context_, bytes, len) == 1; }
  bool finish(unsigned char* out) { return EVP_DigestFinal_ex(context_, out, nullptr) == 1; }
#endif
  bool append(std::string_view chunk) {
    return chunk.empty() || update(reinterpret_cast<const unsigned char*>(chunk.data()), chunk.size());
  }
  std::string hexDigest() {
    unsigned char hash[32];
    if (!finish(hash)) return {};
    static constexpr char hex[] = "0123456789abcdef";
    std::string result(64, '0');
    for (size_t i = 0; i < sizeof(hash); ++i) {
      result[2 * i] = hex[hash[i] >> 4];
      result[2 * i + 1] = hex[hash[i] & 15];
    }
    return result;
  }
};
}  // namespace

std::string digest(std::string_view bytes) {
  Hash hash;
  if (!hash.begin() || !hash.append(bytes)) return {};
  return hash.hexDigest();
}

Error Files::version(const std::string& name, std::string& result) {
  Hash hash;
  if (!hash.begin()) return Error::Io;
  auto error = stream(
      name, [&](size_t, std::string_view chunk) { return hash.append(chunk) ? Error::Ok : Error::Io; });
  if (error != Error::Ok) return error;
  result = hash.hexDigest();
  return result.empty() ? Error::Io : Error::Ok;
}

Error Files::read(const std::string& name, Buffer& bytes) {
  size_t received = 0;
  auto error = stream(name, [&](size_t length, std::string_view chunk) {
    if (!received) {
      if (auto e = bytes.allocate(length); e != Error::Ok) return e;
    }
    if (length != bytes.size || chunk.size() > bytes.size - received) return Error::Io;
    if (!chunk.empty()) std::memcpy(bytes.data.get() + received, chunk.data(), chunk.size());
    received += chunk.size();
    return Error::Ok;
  });
  if (error == Error::Ok && received != bytes.size) return Error::Io;
  return error;
}

Error validate(std::string_view bytes, Format* format) {
  if (bytes.size() > kMaxBytes) return Error::TooLarge;
  Format style;
  style.bom = bytes.substr(0, 3) == "\xef\xbb\xbf";
  if (style.bom) bytes.remove_prefix(3);
  bool cr = false, lf = false;
  size_t count = 0;
  const bool valid = szvim::VisitUtf8(bytes, [&](char32_t c) {
    if (cr && c != '\n') return false;
    if (c == '\r') {
      cr = true;
      return true;
    }
    if (c == '\n') {
      if (cr)
        style.crlf = true;
      else
        lf = true;
      cr = false;
    } else if ((c < 32 && c != '\t') || (c >= 127 && c <= 159)) {
      return false;
    }
    return ++count <= szvim::Editor::kMaxText;
  });
  if (count > szvim::Editor::kMaxText) return Error::TooLarge;
  if (!valid || cr || (lf && style.crlf)) return Error::InvalidText;
  if (format) *format = style;
  return Error::Ok;
}

szvim::Text unpack(std::string_view bytes, Format format, szvim::Text text) {
  if (format.bom) bytes.remove_prefix(3);
  text.clear();
  text.reserve(szvim::Editor::kMaxText);
  szvim::VisitUtf8(bytes, [&](char32_t c) {
    if (c != '\r') text += c;
    return true;
  });
  return text;
}

Error pack(szvim::View text, Format style, Buffer& target) {
  auto e = target.allocate(szvim::ByteCount(text, style.crlf, style.bom));
  if (e == Error::Ok) szvim::EncodeInto(target.data.get(), text, style.crlf, style.bom);
  return e;
}

Error Buffer::allocate(uint64_t length) {
  size = 0;
  if (length > kMaxBytes) return Error::TooLarge;
  if (length > capacity) {
    data.reset(new (std::nothrow) char[length]);
    capacity = data ? length : 0;
    if (!data) return Error::Memory;
  }
  size = length;
  return Error::Ok;
}

Error Documents::recover(const std::string& name) {
  const auto old = name + std::string(kBackup);
  const auto stage = name + std::string(kStage);
  if (files_.exists(old)) {
    if (files_.exists(name)) {
      // Leave the backup available for manual recovery on any read failure.
      Buffer committed;
      if (files_.read(name, committed) != Error::Ok || validate(committed.view()) != Error::Ok)
        return Error::Io;
      // SdFat can persist an empty destination before linking the source.
      // With both side files still present this cannot be an acknowledged
      // empty save. Roll back the placeholder, even if it is valid UTF-8.
      if (!committed.size && files_.exists(stage)) {
        if (!files_.remove(name) || !files_.move(old, name)) return Error::Io;
      } else if (!files_.discard(old, name))
        return Error::Io;
    } else if (!files_.move(old, name))
      return Error::Io;
  }
  if (files_.exists(stage)) {
    if (files_.exists(name) ? !files_.discard(stage, name) : !files_.remove(stage)) return Error::Io;
  }
  return recoverCreation(name);
}

Error Documents::recoverCreation(const std::string& name) {
  const auto added = name + std::string(kCreate);
  if (files_.exists(added)) {
    if (!files_.exists(name)) return files_.remove(added) ? Error::Ok : Error::Io;
    // Creation has no original. A destination can only have appeared
    // after the complete .pw-add file was closed and verified.
    Buffer current;
    if (files_.read(name, current) != Error::Ok) return Error::Io;
    if (!current.size) {
      if (files_.read(added, current) != Error::Ok || validate(current.view()) != Error::Ok) return Error::Io;
      if (!files_.remove(name) || !files_.move(added, name)) return Error::Io;
    } else if (!files_.discard(added, name)) {
      return Error::Io;
    }
  }
  return Error::Ok;
}

Error Documents::list(std::vector<FileInfo>& out) {
  out.clear();
  std::vector<std::string> pending;
  bool full = false;
  // Never mutate a FAT directory under an open iterator.
  if (!files_.visit([&](std::string_view name, uint64_t) {
        const bool added = ends(name, kCreate);
        if (ends(name, kBackup) || ends(name, kStage) || added) {
          name.remove_suffix(kBackup.size());
          auto title = name;
          if (added && ends(title, kTrash)) title.remove_suffix(std::char_traits<char>::length(kTrash));
          if (validName(title)) {
            if (pending.size() >= 2 * kMaxFiles) {
              full = true;
              return false;
            }
            pending.emplace_back(name);
          }
        }
        return true;
      }))
    return Error::Io;
  if (full) return Error::Full;
  for (const auto& name : pending) {
    const auto error = ends(name, kTrash) ? recoverCreation(name) : recover(name);
    if (error != Error::Ok) return error;
  }
  if (!files_.visit([&](std::string_view name, uint64_t size) {
        if (!validName(name)) return true;
        if (out.size() >= kMaxFiles) {
          full = true;
          return false;
        }
        out.push_back({std::string(name), size});
        return true;
      }))
    return Error::Io;
  if (full) return Error::Full;
  std::sort(out.begin(), out.end(), [](const FileInfo& a, const FileInfo& b) { return a.name < b.name; });
  return Error::Ok;
}

Error Documents::get(const std::string& name, Buffer& out) {
  if (!validName(name)) return Error::InvalidName;
  if (auto e = recover(name); e != Error::Ok) return e;
  if (auto e = files_.read(name, out); e != Error::Ok) return e;
  return validate(out.view());
}

Error Documents::canCreate(const std::string& name) {
  if (!validName(name)) return Error::InvalidName;
  if (auto e = recover(name); e != Error::Ok) return e;
  if (files_.exists(name)) return Error::Conflict;
  const std::string key = lower(name);
  size_t count = 0;
  bool duplicate = false;
  if (!files_.visit([&](std::string_view other, uint64_t) {
        if (validName(other)) {
          ++count;
          duplicate = lower(other) == key;
        }
        return !duplicate;
      }))
    return Error::Io;
  if (duplicate) return Error::Conflict;
  return count < kMaxFiles ? Error::Ok : Error::Full;
}

Error Documents::put(const std::string& name, std::string_view bytes, std::string_view base) {
  if (!validName(name)) return Error::InvalidName;
  if (auto e = validate(bytes); e != Error::Ok) return e;
  if (base.empty()) {
    if (auto e = canCreate(name); e != Error::Ok) return e;
  } else {
    if (auto e = recover(name); e != Error::Ok) return e;
    std::string current;
    auto e = files_.version(name, current);
    if (e == Error::NotFound) return Error::Conflict;
    if (e != Error::Ok) return e;
    if (current != base) return Error::Conflict;
    if (digest(bytes) == current) return Error::Ok;
  }

  return publish(name, bytes, !base.empty());
}

Error Documents::publish(const std::string& name, std::string_view bytes, bool replace) {
  const auto stage = name + std::string(replace ? kStage : kCreate), old = name + std::string(kBackup);
  if (!files_.create(stage, bytes)) return Error::Io;
  auto remaining = bytes;
  const auto checked = files_.stream(stage, [&](size_t length, std::string_view chunk) {
    if (length != bytes.size() || remaining.substr(0, chunk.size()) != chunk) return Error::Io;
    remaining.remove_prefix(chunk.size());
    return Error::Ok;
  });
  if (checked != Error::Ok) return checked;
  if (!remaining.empty()) return Error::Io;
  if (replace && !files_.move(name, old)) return Error::Io;
  if (!files_.move(stage, name)) {
    if (replace) files_.move(old, name);
    return Error::Io;
  }
  // The new file is committed. A failed cleanup is retried on the next access.
  if (replace) files_.remove(old);
  return Error::Ok;
}

Error Documents::relocate(const std::string& from, const std::string& to, Buffer* scratch) {
  // User-visible names cannot be recognized as rename aliases at boot.
  // Publish an independent verified copy before releasing the old name.
  // An interruption may leave two complete drafts, never a shared chain.
  Buffer local;
  Buffer& data = scratch ? *scratch : local;
  if (auto e = files_.read(from, data); e != Error::Ok) return e;
  if (auto e = validate(data.view()); e != Error::Ok) return e;
  if (auto e = publish(to, data.view(), false); e != Error::Ok) return e;
  return files_.remove(from) ? Error::Ok : Error::Io;
}

Error Documents::rename(const std::string& name, const std::string& next, Buffer* scratch) {
  if (!validName(name) || !validName(next)) return Error::InvalidName;
  if (auto e = recover(name); e != Error::Ok) return e;
  if (!files_.exists(name)) return Error::NotFound;
  if (files_.exists(next)) return Error::Conflict;
  if (auto e = canCreate(next); e != Error::Ok && e != Error::Full) return e;
  return relocate(name, next, scratch);
}

Error Documents::trash(const std::string& name, Buffer* scratch) {
  if (!validName(name)) return Error::InvalidName;
  if (auto e = recover(name); e != Error::Ok) return e;
  if (!files_.exists(name)) return Error::NotFound;
  const auto dest = name + kTrash;
  if (auto e = recoverCreation(dest); e != Error::Ok) return e;
  if (files_.exists(dest)) return Error::Conflict;
  return relocate(name, dest, scratch);
}

Error Documents::restore(const std::string& name, Buffer* scratch) {
  if (auto e = canCreate(name); e != Error::Ok) return e;
  const auto src = name + kTrash;
  if (auto e = recoverCreation(src); e != Error::Ok) return e;
  return relocate(src, name, scratch);
}
}  // namespace writer
