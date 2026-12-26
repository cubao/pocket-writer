#include <KeyboardReports.h>

#include <fstream>
#include <iostream>

#include "fixtures.h"
#include "keyboard.h"

// Feed packets emitted by the Mac tests into the production X4 decoder, not
// a second implementation of its key translation and szvim command logic.
bool testReceiver(const char* file, const char* layout) {
  std::ifstream input(file, std::ios::binary);
  const int n = input.get();
  if (n < 1 || n > 255) return false;
  uint8_t bytes[255];
  if (!input.read(reinterpret_cast<char*>(bytes), n)) return false;
  freeink::KeyboardMap map;
  map.read(bytes, n);
  if (!map.accepts(1) || map.accepts(0) || map.accepts(2)) return false;

  test::Fixture f;
  writer::Workspace app(f.docs);
  app.configure("full", layout);
  app.start();
  freeink::KeyboardReports reports;
  uint32_t now = 0;
  bool firstSave = false;
  while (input.read(reinterpret_cast<char*>(bytes), 8)) {
    reports.feed(bytes, 8, ++now);
    freeink::KeyEvent ev;
    while (reports.pop(ev, now)) {
      auto key = writer::editorKey(app, ev);
      app.key(key, now);
      if (key == "Ctrl+S") firstSave = f.tmp.get("draft.txt") == "你好";
    }
  }
  return input.eof() && !input.gcount() && !reports.takeOverflow() && firstSave && !app.dirty() &&
         f.tmp.get("draft.txt") == "你好iU";
}

int main(int argc, char** argv) {
  if (argc != 3 || !testReceiver(argv[1], "dvorak-mod") || !testReceiver(argv[2], "qwerty")) return 1;
  std::cout << "Both layout paths passed the X4 HID, szvim, pinyin and save checks.\n";
}
