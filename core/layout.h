#pragma once

#include "editor/editor.h"

namespace writer {
// One 800 x 480 landscape screen. A fixed grid keeps Vim, CJK, tabs and
// soft-wrapped page navigation in agreement. Columns are counted from zero.
inline constexpr size_t kColumns = 64, kRows = 12, kGutter = 5;
struct Line {
  size_t first = 0, end = 0, number = 1, column = 0;
  bool final = false;
};
struct Cursor {
  size_t row, number, column, offset;
};

// Recompute only as far as needed. A 6144-newline document costs no more
// layout memory than an empty one.
class Lines {
 public:
  explicit Lines(const szvim::Editor& e)
      : text_(e.text()),
        width_(kColumns - (e.options().line_numbers ? kGutter : 0)),
        insert_(e.mode() == szvim::Mode::Insert ? e.cursor() : szvim::View::npos) {}
  bool next(Line& out);
  size_t width() const { return width_; }

 private:
  szvim::View text_;
  size_t width_, insert_, pos_ = 0, number_ = 1, column_ = 0;
};
Cursor locate(const szvim::Editor& editor);
void movePage(szvim::Editor& editor, bool forward);
}  // namespace writer
