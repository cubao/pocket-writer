#include "layout.h"

namespace writer {
bool Lines::next(Line& line) {
  if (pos_ > text_.size()) return false;
  line = {pos_, pos_, number_, column_, false};
  while (pos_ < text_.size() && text_[pos_] != '\n') {
    auto width = szvim::Width(text_[pos_], column_);
    if (column_ - line.column + width > width_) break;
    column_ += width;
    ++pos_;
  }
  line.end = pos_;
  if (pos_ == text_.size() || text_[pos_] == '\n') {
    // ciw may remove the entire continuation. Keep its insertion cell on
    // that row until the first replacement character arrives or Insert ends.
    if (pos_ == insert_ && column_ - line.column == width_) return true;
    line.final = true;
    ++pos_;
    ++number_;
    column_ = 0;
  }
  return true;
}

Cursor locate(const szvim::Editor& e) {
  Lines lines(e);
  Line line;
  size_t row = 0;
  while (lines.next(line)) {
    if (e.cursor() <= line.end) {
      auto offset =
          szvim::Cells(szvim::View(e.text()).substr(line.first, e.cursor() - line.first), line.column);
      // Before a wrapped tab or wide glyph there can still be one free cell.
      if (e.cursor() < line.end || line.final || (e.mode() == szvim::Mode::Insert && offset < lines.width()))
        return {row, line.number, line.column + offset, offset};
    }
    ++row;
  }
  return {};
}

void movePage(szvim::Editor& e, bool forward) {
  const auto here = locate(e);
  const size_t target = forward ? here.row + kRows - 2 : here.row - std::min(here.row, kRows - 2);
  Lines lines(e);
  Line line;
  for (size_t i = 0; i <= target && lines.next(line); ++i) {
  }
  size_t pos = line.first, offset = 0;
  while (pos < line.end) {
    offset += szvim::Width(e.text()[pos], line.column + offset);
    if (offset > here.offset) break;
    ++pos;
  }
  if (pos == line.end && pos > line.first && (!line.final || e.mode() == szvim::Mode::Normal)) --pos;
  e.Sync({}, pos, pos);
}
}  // namespace writer
