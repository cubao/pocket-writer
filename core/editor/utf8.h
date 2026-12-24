// GPL-3.0. Text positions in the editor count Unicode scalar values.
#pragma once

#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>

namespace szvim {
using Text = std::u32string;
using View = std::u32string_view;

template <typename Consumer>
bool VisitUtf8(std::string_view input, Consumer consume) {
  for (size_t i = 0; i < input.size();) {
    unsigned char b = input[i++];
    if (b < 128) {
      if (!consume(b)) return false;
      continue;
    }
    int more = b < 0xe0 ? 1 : b < 0xf0 ? 2 : 3;
    if (b < 0xc2 || b > 0xf4 || i + more > input.size()) return false;
    char32_t c = b & (0x3f >> more);
    for (int j = 0; j < more; ++j) {
      unsigned char t = input[i++];
      if ((t & 0xc0) != 0x80) return false;
      c = (c << 6) | (t & 63);
    }
    if ((more == 2 && c < 0x800) || (more == 3 && c < 0x10000) || (c >= 0xd800 && c <= 0xdfff) ||
        c > 0x10ffff)
      return false;
    if (!consume(c)) return false;
  }
  return true;
}

// External input is validated with VisitUtf8 before constructing a document.
inline Text Decode(std::string_view input) {
  Text result;
  if (!VisitUtf8(input, [&](char32_t c) {
        result += c;
        return true;
      }))
    return {};
  return result;
}

inline size_t ByteCount(View text, bool crlf = false, bool bom = false) {
  size_t size = bom ? 3 : 0;
  for (char32_t c : text) {
    if (crlf && c == '\n') ++size;
    size += c < 128 ? 1 : c < 0x800 ? 2 : c < 0x10000 ? 3 : 4;
  }
  return size;
}

// The caller supplies exactly ByteCount() bytes. A fixed-size card transfer
// buffer avoids allocating a second, potentially very large std::string.
inline void EncodeInto(char* out, View text, bool crlf = false, bool bom = false) {
  if (bom) {
    *out++ = '\xef';
    *out++ = '\xbb';
    *out++ = '\xbf';
  }
  for (char32_t c : text) {
    if (c < 128) {
      if (crlf && c == '\n') *out++ = '\r';
      *out++ = static_cast<char>(c);
      continue;
    }
    if (c < 0x800) {
      *out++ = static_cast<char>(0xc0 | (c >> 6));
    } else {
      if (c < 0x10000) {
        *out++ = static_cast<char>(0xe0 | (c >> 12));
      } else {
        *out++ = static_cast<char>(0xf0 | (c >> 18));
        *out++ = static_cast<char>(0x80 | ((c >> 12) & 63));
      }
      *out++ = static_cast<char>(0x80 | ((c >> 6) & 63));
    }
    *out++ = static_cast<char>(0x80 | (c & 63));
  }
}

inline std::string Encode(View text, bool crlf = false, bool bom = false) {
  std::string out(ByteCount(text, crlf, bom), '\0');
  EncodeInto(out.data(), text, crlf, bom);
  return out;
}
}  // namespace szvim
