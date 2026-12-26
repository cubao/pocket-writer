#include "screen.h"

#include <algorithm>
#include <cstring>

extern "C" const uint8_t writer_font[];

namespace writer {
namespace {
using std::to_string;
constexpr int left = 16, right = 784, cell = 12, body = 46, step = 28, divider = 384;
struct Glyphs {
  char32_t first, last;
  int offset, pitch;
};
constexpr Glyphs glyphs[] = {
#include "../assets/font.inc"
};

int pixels(std::string_view label) {
  int cells = 0;
  szvim::VisitUtf8(label, [&](char32_t c) {
    cells += szvim::Width(c, cells);
    return true;
  });
  return cells * cell;
}

std::string count(size_t current, size_t total) {
  return to_string(current) + "/" + to_string(total);
}
}  // namespace

void Screen::rect(int x, int y, int w, int h, bool black) {
  const int xEnd = std::min(width, x + w), yEnd = std::min(height, y + h);
  for (int j = std::max(0, y); j < yEnd; ++j) {
    auto* scan = pixels_ + j * (width / 8);
    for (int i = std::max(0, x); i < xEnd; ++i) {
      uint8_t bit = 128 >> (i & 7);
      if (black)
        scan[i >> 3] &= ~bit;
      else
        scan[i >> 3] |= bit;
    }
  }
}

void Screen::glyph(int x, int y, char32_t ch, bool inverse) {
  if (ch <= ' ' || x < 0 || y < 0 || y + 24 > height) return;
  const int advance = cell * szvim::Width(ch, 0);
  if (!advance || x + advance > width) return;
  for (const auto& run : glyphs) {
    if (ch < run.first || ch > run.last) continue;
    const auto* bits = writer_font + run.offset + (ch - run.first) * 24 * run.pitch;
    for (int j = 0; j < 24; ++j) {
      auto* scan = pixels_ + (y + j) * (width / 8);
      for (int i = 0; i < advance; ++i) {
        if (!(bits[i >> 3] & (128 >> (i & 7)))) continue;
        int k = x + i;
        uint8_t bit = 128 >> (k & 7);
        if (inverse)
          scan[k >> 3] |= bit;
        else
          scan[k >> 3] &= ~bit;
      }
      bits += run.pitch;
    }
    return;
  }
  // Missing glyphs retain their column width and original Unicode on disk.
  rect(x + 2, y + 4, advance - 4, 16, !inverse);
  rect(x + 3, y + 5, advance - 6, 14, inverse);
}

void Screen::print(int x, int y, std::string_view text, int end, bool inverse) {
  int col = 0;
  szvim::VisitUtf8(text, [&](char32_t ch) {
    const int n = szvim::Width(ch, col);
    if (x + (col + n) * cell > end) return false;
    glyph(x + col * cell, y, ch, inverse);
    col += n;
    return true;
  });
}

void Screen::begin(std::string_view title, std::string_view badge) {
  std::memset(pixels_, 255, bytes);
  const int n = std::min(pixels(badge), 36 * cell);
  const int end = badge.empty() ? right : right - n - 36;
  print(left, 7, title, end);
  if (!badge.empty()) {
    rect(right - n - 16, 5, n + 16, 28);
    print(right - n - 8, 7, badge, right, true);
  }
  rect(left, 38, right - left, 2);
  rect(left, divider, right - left, 1);
}

void Screen::row(size_t n, std::string_view label, bool selected, std::string_view detail) {
  if (n >= kRows) return;
  int y = body + n * step;
  if (selected) rect(left, y - 2, right - left, 28);
  int x = right - cell - std::min(30 * cell, pixels(detail));
  print(left + cell, y, label, x - cell, selected);
  print(x, y, detail, right - cell, selected);
}

void Screen::footer(std::string_view status, std::string_view hint) {
  print(left, 399, status);
  print(left, 439, hint);
}

int Screen::field(szvim::View text, size_t cursor, int y) {
  const size_t col = szvim::Cells(text.substr(0, cursor));
  size_t offset = 0;
  while (!text.empty() && col - offset >= kColumns - 1) {
    offset += szvim::Width(text.front(), offset);
    text.remove_prefix(1);
  }
  const size_t visible = col - offset;
  int x = left;
  for (auto ch : text) {
    int n = szvim::Width(ch, offset);
    if (x + n * cell > right) break;
    glyph(x, y, ch);
    x += n * cell;
    offset += n;
  }
  // Keep the caret visible at the right edge even in a long name or search.
  const int caret = left + int(visible) * cell;
  rect(caret - 1, y, 2, 24);
  return caret;
}

void Screen::candidate(int x, int y, std::string_view word, int full, int room, bool inverse,
                       std::string_view reference) {
  if (full <= room) return print(x, y, word, x + room, inverse);
  if (!reference.empty() && room >= 6 * cell && word.size() * 2 * cell == size_t(full) * 3) {
    // Equal-length sentence alternatives can share both ends. Center a short
    // excerpt around the first difference. Only flash Han words use this path.
    auto diff = std::mismatch(word.begin(), word.end(), reference.begin(), reference.end());
    const size_t first = (diff.first - word.begin()) / 3;
    const size_t n = word.size() / 3;
    const size_t take = (room / cell - 2) / 2;
    const size_t from = std::min(n - take, first - std::min(first, take / 2));
    if (from) glyph(x, y, U'…');
    const int start = x + (from ? cell : 0);
    print(start, y, word.substr(3 * from, 3 * take), x + room);
    if (from + take < n) glyph(start + int(take) * 2 * cell, y, U'…');
    return;
  }
  // Similar sentences often differ only at the end. Leave up to four Han
  // characters there without slicing UTF-8 or copying the whole candidate.
  const int tail = std::min(4, (room - cell) / (6 * cell)) * 2 * cell;
  const int head = room - tail - cell;
  int offset = 0;
  szvim::VisitUtf8(word, [&](char32_t ch) {
    const int advance = cell * szvim::Width(ch, offset / cell);
    if (offset + advance <= head) glyph(x + offset, y, ch, inverse);
    if (offset >= full - tail) glyph(x + room - full + offset, y, ch, inverse);
    offset += advance;
    return true;
  });
  glyph(x + head, y, U'…', inverse);
}

void Screen::compose(const szvim::Composition& c, const Workspace& app, int caretX, int caretY) {
  const auto& scheme = app.pinyin();
  std::string badge = c.dynamic() ? "短语" : c.literal() ? "原文" : scheme.label;
  if (c.pages() > 1) badge += "  " + count(c.page + 1, c.pages());

  constexpr size_t maxColumns = 5;
  constexpr size_t pageSize = szvim::Composition::page_size;
  static_assert(pageSize <= 2 * maxColumns);
  const size_t first = c.page * pageSize;
  const size_t total = std::min(c.candidates.size() - first, pageSize);
  int widths[pageSize]{}, sum[pageSize + 1]{};
  for (size_t i = 0; i < total; ++i) {
    widths[i] = pixels(c.candidates[first + i].text);
    sum[i + 1] = sum[i] + widths[i] + 3 * cell;
  }
  // Favor five choices on the first row. Move one or more to the second
  // when long sentence candidates would hide more of the document.
  const int minimum = std::max(32 * cell, int(c.raw.size() + 2) * cell + pixels(badge));
  size_t split = std::min(total, maxColumns);
  int inner = std::max(minimum, std::max(sum[split], sum[total] - sum[split]) - cell);
  for (size_t k = split; k > 1 && total - k < maxColumns && inner > minimum; --k) {
    const int span = std::max(sum[k - 1], sum[total] - sum[k - 1]) - cell;
    if (span < inner) {
      split = k - 1;
      inner = std::max(minimum, span);
    }
  }
  // Grow in four-cell increments so short keystrokes don't move the box.
  constexpr int quantum = 4 * cell;
  inner = std::min(right - left - 2 * cell, (inner + quantum - 1) / quantum * quantum);
  const int w = inner + 2 * cell;
  const int h = (total == 0 ? 1 : split == total ? 2 : 3) * step;
  const int x = std::clamp(caretX - cell, left, right - w);
  // Reserve room for a full page before choosing the side. Partial spelling
  // and the last page then stay on the same side of the line being edited.
  const bool below = caretY + 26 + 3 * step <= divider;
  const int y = below ? caretY + 26 : std::min(divider - 2, caretY - 2) - h;
  const int start = x + cell, stop = start + inner;
  rect(x, y, w, h, false);
  rect(x, y, w, 1);
  rect(x, y + h - 1, w, 1);
  rect(x, y, 1, h);
  rect(x + w - 1, y, 1, h);
  rect(std::clamp(caretX - 6, x, x + w - 13), below ? y : y + h - 3, 13, 3);

  print(start, y + 2, c.raw);
  rect(start + int(c.caret) * cell - 1, y + 3, 2, 22);
  // Solid spans are what Space will consume on this page. A dashed tail
  // stays in preedit, e.g. the first half of the next double-pinyin pair.
  const auto& parts = c.split.boundaries;
  const int consumed = total ? c.candidates[first].consumed : 0;
  for (size_t i = 1; i < parts.size(); ++i) {
    const int from = parts[i - 1] * cell, to = parts[i] * cell - 3;
    const int solid = std::clamp(consumed * cell, from, to);
    rect(start + from, y + 25, solid - from, 1);
    for (int pos = solid; pos < to; pos += 6) rect(start + pos, y + 25, 3, 1);
  }
  print(stop - pixels(badge), y + 2, badge);

  // Keep all nine shortcuts visible. Reserve space for the other choices
  // before ellipsizing a long phrase. Selection always uses its full text.
  bool preview = false;
  for (size_t i = 0; i < total;) {
    const int yy = y + 2 + (i < split ? step : step * 2);
    int xx = start;
    const size_t end = i < split ? split : total;
    for (; i < end; ++i) {
      const auto& word = c.candidates[first + i].text;
      int room = stop - xx - 2 * cell;
      for (size_t k = i + 1; k < end; ++k) room -= 3 * cell + std::min(8 * cell, widths[k]);
      const int wordX = xx + 2 * cell;
      if (i == 0) {
        preview = widths[i] > room;
        rect(xx, yy, 2 * cell + std::min(room, widths[i]) + 2, 24);
        rect(xx + 17, yy + 3, 1, 18, false);
      } else {
        rect(xx, yy + 1, 17, 22);
      }
      glyph(xx + 2, yy, U'1' + i, true);
      const bool alternative = i && !c.dynamic() && widths[i] == widths[0];
      candidate(wordX, yy, word, widths[i], room, i == 0,
                alternative ? std::string_view(c.candidates[first].text) : std::string_view{});
      xx = wordX + std::min(room, widths[i]) + cell;
    }
  }

  compositionHint(c, app, preview ? widths[0] : 0);
}

void Screen::compositionHint(const szvim::Composition& c, const Workspace& app, int previewWidth) {
  std::string_view notice = app.notice();
  if (notice.empty() && app.saveFailed()) notice = "保存失败，修改仍在内存中。请重试或用 :w 新文件名";
  if (notice.empty() && c.raw.size() == szvim::Engine::kMaxInput)
    notice = c.literal() ? "输入已达上限，请按 Enter 保留原文" : "拼音已达上限，请先选词或按 Enter 保留字母";
  if (!notice.empty()) {
    rect(left, 436, right - left, 30);
    return print(left + cell, 439, notice, right - cell, true);
  }
  if (previewWidth) {
    const size_t first = c.page * szvim::Composition::page_size;
    print(left, 439, "空格选取");
    return candidate(left + 10 * cell, 439, c.candidates[first].text, previewWidth, right - left - 10 * cell,
                     false);
  }
  if (c.candidates.empty()) {
    if (c.dynamic()) return print(left, 439, "没有匹配项    Esc 取消");
    if (c.literal()) return print(left, 439, "空格 / Enter 保留原文    左右 移动    Esc 取消");
    if (!c.caret) return print(left, 439, "光标前没有拼音    End 移到末尾    Esc 取消");
    const auto& scheme = app.pinyin();
    std::string hint = std::string_view(scheme.id) == "full" ? "全拼" : "双拼每字两键";
    hint += std::string("   你好 ") + scheme.example;
    auto caps = app.keyLayout().keycaps(scheme.example);
    if (caps != scheme.example) hint += "  键帽 " + caps;
    if (!app.prompt()) hint += "   F1 切换方案";
    return print(left, 439, hint + "   Esc 取消");
  }
  print(left, 439,
        c.dynamic() ? "空格 首选    1-9 选词    Esc 取消"
                    : "空格 首选    1-9 选词    [ ] 翻页    Enter 原文    Esc 取消");
}

void Screen::editor(const Workspace& app, const szvim::Editor& e) {
  const auto at = locate(e);
  const auto text = szvim::View(e.text());
  constexpr auto jump = kRows - 2;
  const size_t top = at.row < jump ? 0 : at.row / jump * jump - 1;
  const int origin = left + (e.options().line_numbers ? kGutter * cell : 0);
  const auto ranges = e.SelectionRanges();
  const auto pattern = e.Highlight();
  size_t matchEnd = 0, range = 0;
  Lines lines(e);
  Line line;
  for (size_t row = 0; row < top + kRows && lines.next(line); ++row) {
    if (row < top) continue;
    int y = body + (row - top) * step;
    if (!line.column && e.options().line_numbers) {
      auto num = to_string(line.number);
      print(origin - cell - pixels(num), y, num);
    }
    int x = origin;
    size_t col = line.column;
    for (size_t i = line.first; i <= line.end; ++i) {
      if (i == line.end && !line.final) break;
      char32_t ch = i == line.end ? ' ' : text[i];
      const int cells = szvim::Width(ch, col);
      const int w = std::max(1, cells) * cell;
      const bool here = e.cursor() == i;
      while (range < ranges.size() && i >= ranges[range].end) ++range;
      const bool selected = range < ranges.size() && i >= ranges[range].start;
      const bool inverse = selected || (here && e.mode() != szvim::Mode::Insert);
      if (!pattern.empty() && text.substr(i, pattern.size()) == pattern) matchEnd = i + pattern.size();
      if (selected && ch == '\t') {
        const auto& r = ranges[range];
        int a = i == r.start ? r.trim_left * cell : 0;
        int b = i + 1 == r.end ? r.trim_right * cell : 0;
        rect(x + a, y - 1, w - a - b, 26);
      } else if (inverse) {
        rect(x, y - 1, w, 26);
      }
      glyph(x, y, ch, inverse);
      if (i < matchEnd || (here && selected)) rect(x, y + 25, w, 2);
      col += cells;
      x += cells * cell;
    }
  }

  const int caretX = origin + int(at.offset) * cell;
  const int caretY = body + int(at.row - top) * step;
  const auto& c = e.composition();
  if (e.mode() == szvim::Mode::Insert) {
    // Point into the cell that the next letter will fill, even between spaces.
    rect(caretX - 1, caretY, 2, 24);
    rect(caretX - 1, caretY + 23, 8, 2);
  }

  if (e.mode() == szvim::Mode::Command || e.mode() == szvim::Mode::Search) {
    auto prompt = e.command();
    if (e.mode() == szvim::Mode::Search) prompt = (e.backwards() ? U"?" : U"/") + e.search();
    const int x = field(prompt, prompt.size(), 399);
    if (!c.raw.empty()) return compose(c, app, x, 399);
    print(left, 439, "Enter 确定    Esc 取消");
    return;
  }
  auto status = "行 " + to_string(at.number) + "  列 " + to_string(at.column + 1) + "   " +
                count(text.size(), szvim::Editor::kMaxText) + " 字符   " + app.pinyin().label + "  " +
                app.layoutLabel();
  if (!c.raw.empty()) {
    print(left, 399, status);
    return compose(c, app, caretX, caretY);
  }
  auto hint = app.notice();
  if (hint.empty() && app.saveFailed()) hint = "保存失败，修改仍在内存中。请重试或用 :w 新文件名";
  if (hint.empty() && !e.message().empty()) hint = szvim::Encode(e.message());
  if (hint.empty() && e.IsVisual()) hint = "y 复制    d 剪切    c 修改    Esc 退出选择";
  if (hint.empty())
    hint = e.mode() == szvim::Mode::Normal ? "i 插入    :w 保存    :Te 文稿    F1 / 确认 菜单"
                                           : "Esc 返回    F2 中英    Ctrl+S 保存    F1 菜单";
  footer(status, hint);
}

void Screen::files(const Workspace& app) {
  if (const auto* prompt = app.prompt()) {
    row(1, "文件名");
    constexpr int y = body + step * 3;
    const int x = field(prompt->text(), prompt->cursor(), y);
    if (!prompt->composition().raw.empty()) {
      print(left, 399, "支持 .txt 和 .md，省略扩展名时自动加 .txt");
      return compose(prompt->composition(), app, x, y);
    }
    rect(left, body + step * 4, right - left, 1);
    row(6, "支持 .txt 和 .md，省略扩展名时自动加 .txt");
    row(8, prompt->english() ? "英文输入" : "中文输入");
    return footer(app.notice(), "Enter 确定    F2 中英    Esc 取消");
  }
  const size_t first = app.selected() / kRows * kRows;
  if (app.files().empty()) row(1, "没有文稿，按 n 创建");
  for (size_t i = first; i < std::min(app.files().size(), first + kRows); ++i)
    row(i - first, app.files()[i].name, app.selected() == i, to_string(app.files()[i].size) + " B");
  if (app.page() == Page::Trash) return footer("将所选文稿移入回收站？", "y 确定    其他键取消");
  footer(app.notice().empty() ? "上下选择    Enter 打开    Esc 返回    F1 菜单" : app.notice(),
         "n 新建    r 重命名    d 移入回收站    u 恢复");
}

void Screen::keyboardLayout(const Workspace& app) {
  begin("键盘布局", std::string("当前  ") + app.layoutLabel());
  for (size_t i = 0; i < std::size(Workspace::kLayouts); ++i)
    row(i, Workspace::kLayouts[i].label(), i == app.choiceIndex());

  // Draw the unshifted keys from the same table that decodes physical HID presses.
  const auto& preview = Workspace::kLayouts[app.choiceIndex()];
  rect(left, 163, right - left, 1);
  print(left + cell, 172, std::string("键位预览    ") + preview.label());
  constexpr std::string_view keys[] = {"`1234567890-=", "qwertyuiop[]\\", "asdfghjkl;'", "zxcvbnm,./"};
  constexpr int offset[] = {0, 27, 41, 68};
  for (size_t r = 0; r < std::size(keys); ++r) {
    int x = 37 + offset[r];
    const int y = 205 + int(r) * 43;
    for (char key : keys[r]) {
      rect(x, y, 48, 36);
      rect(x + 1, y + 1, 46, 34, false);
      glyph(x + 18, y + 6, preview.map(key));
      x += 54;
    }
  }
  footer("布局用于 Vim、拼音和英文输入。Ctrl 组合键保留原键位。",
         "上下选择    确认 / Enter 应用    返回 / Esc 取消");
}

void Screen::pinyin(const Workspace& app) {
  begin("拼音方案", std::string("当前  ") + app.pinyin().label);
  static_assert(std::size(Workspace::kSchemes) <= kRows);
  for (size_t i = 0; i < std::size(Workspace::kSchemes); ++i) {
    const auto& item = Workspace::kSchemes[i];
    row(i, std::string(item.label) + (i ? "双拼" : ""), i == app.choiceIndex(),
        std::string(":ime ") + item.id);
  }
  const auto& preview = Workspace::kSchemes[app.choiceIndex()];
  const auto caps = app.keyLayout().keycaps(preview.example);
  footer(std::string("你好    ") + preview.example + "      " + app.layoutLabel() + " 美式键帽    " + caps,
         "上下选择    确认 / Enter 应用    返回 / Esc 取消");
}

void Screen::draw(const Workspace& app, bool connected) {
  const std::string bt = connected ? "已连接" : "未连接";
  switch (app.page()) {
    case Page::Editor: {
      const auto& e = *app.editor();
      const auto title = (app.saveFailed() ? "! " : app.dirty() ? "* " : "") + app.name();
      begin(title, std::string(e.ModeName()) + (e.english() ? "  英  " : "  中  ") + bt);
      editor(app, e);
      if (!connected && app.notice().empty() && !app.saveFailed() && e.message().empty() &&
          e.composition().raw.empty()) {
        rect(left, 439, right - left, 25, false);
        print(left, 439, "机身右键 配对键盘    左键 文稿    确认 菜单");
      }
      return;
    }
    case Page::Menu:
      begin("口袋写字机", bt);
      for (size_t i = 0; i < std::size(Workspace::kMenu); ++i) {
        const auto& item = Workspace::kMenu[i];
        const char* detail = "";
        if (item.command == MenuItem::Layout) detail = app.layoutLabel();
        if (item.command == MenuItem::Pinyin) detail = app.pinyin().label;
        row(i + 1, item.label, i == app.menuIndex(), detail);
      }
      return footer(app.notice(), "上下选择    确认 / Enter 打开    返回 / Esc 取消");
    case Page::Layout:
      return keyboardLayout(app);
    case Page::Pinyin:
      return pinyin(app);
    case Page::New:
      begin("新建文稿", bt);
      break;
    case Page::Rename:
      begin("重命名", bt);
      break;
    case Page::Trash:
    case Page::Files:
      begin("文稿  /Writer", count(app.files().empty() ? 0 : app.selected() + 1, app.files().size()));
      break;
    case Page::Suspended:
      return begin("口袋写字机");
  }
  files(app);
}
}  // namespace writer
