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
  writer::Workspace reference(f.docs);
  reference.configure("full", "dvorak4tzx");
  const std::string base = R"(`1234567890-=qwertyuiop[]\asdfghjkl;'zxcvbnm,./ )";
  const std::string shifted = R"(~!@#$%^&*()_+QWERTYUIOP{}|ASDFGHJKL:"ZXCVBNM<>? )";
  const std::string positions = base + shifted + shifted;
  if (base.size() != 48 || shifted.size() != 48) return false;
  size_t checked = 0;
  freeink::KeyboardReports reports;
  uint32_t now = 0;
  bool firstSave = false, searchCandidate = false, searchResult = false, insertCandidate = false;
  while (input.read(reinterpret_cast<char*>(bytes), 8)) {
    reports.feed(bytes, 8, ++now);
    freeink::KeyEvent ev;
    while (reports.pop(ev, now)) {
      auto key = writer::editorKey(app, ev);
      if (checked < positions.size()) {
        if (key != reference.remap(positions[checked++])) return false;
        continue;
      }
      app.key(key, now);
      if (std::string_view(app.scheme()) != "ziranma") {
        if (key == "Ctrl+S") firstSave = f.tmp.get("draft.txt") == "你好";
        continue;
      }
      if (!app.editor()) return false;
      const auto& editor = *app.editor();
      const auto& ime = editor.composition();
      if (editor.mode() == szvim::Mode::Search) {
        if (ime.raw == "nihk")
          searchCandidate = !ime.candidates.empty() && ime.candidates.front().text == "你好";
        if (key == " ")
          searchResult = editor.search() == U"你好" && !app.dirty() && f.tmp.get("draft.txt") == "你好iU";
      }
      if (editor.mode() == szvim::Mode::Insert && ime.raw == "vswf")
        insertCandidate = !ime.candidates.empty() && ime.candidates.front().text == "中文";
    }
  }
  return input.eof() && !input.gcount() && !reports.takeOverflow() && checked == positions.size() &&
         firstSave && searchCandidate && searchResult && insertCandidate && !app.dirty() &&
         f.tmp.get("draft.txt") == "你好iU中文";
}

int main(int argc, char** argv) {
  if (argc != 3 || !testReceiver(argv[1], "") || !testReceiver(argv[2], "qwerty")) return 1;
  std::cout << "Both paths passed 95 printable ASCII keys, both Shifts, full pinyin, Ziranma, "
               "search and saving.\n";
}
