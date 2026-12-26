// GPL-3.0. Literal preedit keys from shouzibilu 7fbc6c3. See NOTICE.md.
#pragma once

#include <algorithm>
#include <string_view>

namespace szvim {

// An unbound hyphen turns the whole preedit into a literal word. Uppercase
// letters and digits then belong to the word too (e.g. utf-8, x-API).
inline bool ExtendsLiteralWord(char32_t ch, bool literal) {
  return ch == '-' || (literal && ((ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9')));
}

inline bool IsLiteralWord(std::string_view raw) {
  // Moving the caret and deleting the hyphen can leave e.g. "utf8".
  return std::any_of(raw.begin(), raw.end(), [](char ch) { return ExtendsLiteralWord(ch, true); });
}

}  // namespace szvim
