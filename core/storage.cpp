#include "storage.h"

#include <algorithm>
#include <new>

#ifdef ARDUINO
#include <mbedtls/sha256.h>
#elif defined(__APPLE__)
#include <CommonCrypto/CommonDigest.h>
#else
#include <openssl/sha.h>
#endif

namespace writer {
namespace {
constexpr std::string_view kBackup = ".pw-old";
constexpr std::string_view kStage = ".pw-new";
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

std::string digest(std::string_view bytes) {
  unsigned char hash[32];
  auto* data = reinterpret_cast<const unsigned char*>(bytes.empty() ? "" : bytes.data());
#ifdef ARDUINO
  if (mbedtls_sha256(data, bytes.size(), hash, 0)) return {};
#elif defined(__APPLE__)
  CC_SHA256(data, static_cast<CC_LONG>(bytes.size()), hash);
#else
  if (!SHA256(data, bytes.size(), hash)) return {};
#endif
  static constexpr char hex[] = "0123456789abcdef";
  std::string result(64, '0');
  for (size_t i = 0; i < sizeof(hash); ++i) {
    result[2 * i] = hex[hash[i] >> 4];
    result[2 * i + 1] = hex[hash[i] & 15];
  }
  return result;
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

szvim::Text unpack(std::string_view bytes, Format format) {
  if (format.bom) bytes.remove_prefix(3);
  szvim::Text text;
  text.reserve(szvim::Editor::kMaxText);
  szvim::VisitUtf8(bytes, [&](char32_t c) {
    if (c != '\r') text += c;
    return true;
  });
  return text;
}

std::string pack(szvim::View text, Format style) {
  return szvim::Encode(text, style.crlf, style.bom);
}

Error Buffer::allocate(uint64_t length) {
  size = 0;
  data.reset();
  if (length > kMaxBytes) return Error::TooLarge;
  if (!length) return Error::Ok;
  data.reset(new (std::nothrow) char[length]);
  if (!data) return Error::Memory;
  size = length;
  return Error::Ok;
}

Error Documents::recover(const std::string& name) {
  const auto old = name + std::string(kBackup);
  if (files_.exists(old)) {
    if (files_.exists(name)) {
      // Leave the backup available for manual recovery on any read failure.
      Buffer committed;
      if (files_.read(name, committed) != Error::Ok || validate(committed.view()) != Error::Ok)
        return Error::Io;
      if (!files_.remove(old)) return Error::Io;
    } else if (!files_.move(old, name))
      return Error::Io;
  }
  const auto stage = name + std::string(kStage);
  if (files_.exists(stage) && !files_.remove(stage)) return Error::Io;
  return Error::Ok;
}

Error Documents::list(std::vector<FileInfo>& out) {
  out.clear();
  std::vector<std::string> pending;
  bool full = false;
  // Never mutate a FAT directory under an open iterator.
  if (!files_.visit([&](std::string_view name, uint64_t) {
        if (ends(name, kBackup) || ends(name, kStage)) {
          name.remove_suffix(kBackup.size());
          if (validName(name)) {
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
  for (const auto& name : pending)
    if (auto error = recover(name); error != Error::Ok) return error;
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
    Buffer current;
    auto e = get(name, current);
    if (e == Error::NotFound) return Error::Conflict;
    if (e != Error::Ok) return e;
    if (digest(current.view()) != base) return Error::Conflict;
    if (current.view() == bytes) return Error::Ok;
  }

  const auto stage = name + std::string(kStage), old = name + std::string(kBackup);
  if (!files_.create(stage, bytes)) return Error::Io;
  {
    Buffer check;
    const auto e = files_.read(stage, check);
    if (e != Error::Ok || check.view() != bytes) return e == Error::Ok ? Error::Io : e;
  }
  if (!base.empty() && !files_.move(name, old)) return Error::Io;
  if (!files_.move(stage, name)) {
    if (!base.empty()) files_.move(old, name);
    return Error::Io;
  }
  // The new file is committed. A failed cleanup is retried on the next access.
  if (!base.empty()) files_.remove(old);
  return Error::Ok;
}

Error Documents::rename(const std::string& name, const std::string& next) {
  if (!validName(name) || !validName(next)) return Error::InvalidName;
  if (auto e = recover(name); e != Error::Ok) return e;
  if (!files_.exists(name)) return Error::NotFound;
  if (files_.exists(next)) return Error::Conflict;
  if (auto e = canCreate(next); e != Error::Ok && e != Error::Full) return e;
  return files_.move(name, next) ? Error::Ok : Error::Io;
}

Error Documents::trash(const std::string& name) {
  if (!validName(name)) return Error::InvalidName;
  if (auto e = recover(name); e != Error::Ok) return e;
  if (!files_.exists(name)) return Error::NotFound;
  if (files_.exists(name + kTrash)) return Error::Conflict;
  return files_.move(name, name + kTrash) ? Error::Ok : Error::Io;
}

Error Documents::restore(const std::string& name) {
  if (auto e = canCreate(name); e != Error::Ok) return e;
  if (!files_.exists(name + kTrash)) return Error::NotFound;
  return files_.move(name + kTrash, name) ? Error::Ok : Error::Io;
}
}  // namespace writer
