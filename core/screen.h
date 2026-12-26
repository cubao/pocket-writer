#pragma once

#include "layout.h"
#include "workspace.h"

namespace writer {
// Borrows the panel's native 1-bit framebuffer. No off-screen copy.
class Screen {
 public:
  static constexpr int width = 800, height = 480, bytes = width * height / 8;
  explicit Screen(uint8_t* pixels) : pixels_(pixels) {}
  void draw(const Workspace& app, bool connected);

  // Same chrome for the pairing, Wi-Fi and hardware status pages.
  void begin(std::string_view title, std::string_view badge = {});
  void row(size_t n, std::string_view label, bool selected = false, std::string_view right = {});
  void footer(std::string_view status, std::string_view hint);

 private:
  void rect(int x, int y, int w, int h, bool black = true);
  void glyph(int x, int y, char32_t ch, bool inverse = false);
  void print(int x, int y, std::string_view s, int right = 784, bool inverse = false);
  int field(szvim::View text, size_t cursor, int y);
  void candidate(int x, int y, std::string_view word, int full, int room, bool inverse,
                 std::string_view reference = {});
  void compositionHint(const szvim::Composition& c, const Workspace& app, int previewWidth);
  void compose(const szvim::Composition& c, const Workspace& app, int caretX, int caretY);
  void editor(const Workspace& app, const szvim::Editor& e);
  void files(const Workspace& app);
  void keyboardLayout(const Workspace& app);
  void pinyin(const Workspace& app);

  uint8_t* pixels_;
};
}  // namespace writer
