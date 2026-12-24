#include <array>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

#include "host_files.h"
#include "screen.h"

namespace {
using namespace writer;

void replay(Workspace& app, std::string_view keys) {
  uint32_t now = 0;
  const auto chars = szvim::Decode(keys);
  if (chars.empty() && !keys.empty()) throw std::runtime_error("Expected UTF-8 keys");
  for (size_t i = 0; i < chars.size(); ++i) {
    std::string key;
    if (chars[i] == '<') {
      const auto end = chars.find('>', i);
      if (end == szvim::Text::npos) throw std::runtime_error("Expected <key> or <lt>");
      key = szvim::Encode(szvim::View(chars).substr(i + 1, end - i - 1));
      if (key == "Esc") key = "Escape";
      if (key == "lt") key = "<";
      i = end;
    } else {
      key = chars[i] == '\n' ? "Enter" : szvim::Encode(szvim::View(chars).substr(i, 1));
      if (key.size() == 1) key = app.remap(key[0]);
    }
    app.key(key, now++);
    auto action = app.takeAction();
    if (action != Action::None && action != Action::Refresh)
      throw std::runtime_error("Hardware mode requested during key replay");
  }
}

void writeFrame(const Workspace& app, const std::string& path) {
  std::array<uint8_t, Screen::bytes> frame{};
  Screen(frame.data()).draw(app, true);
  std::ofstream out(path, std::ios::binary);
  out << "P4\n" << Screen::width << " " << Screen::height << "\n";
  // P4 writes black as one, the panel uses zero.
  for (uint8_t value : frame) out.put(static_cast<char>(~value));
  if (!out) throw std::runtime_error("Cannot write " + path);
}
}  // namespace

int main(int argc, char** argv) try {
  std::string root, name, keys, frame;
  for (int i = 1; i < argc; ++i) {
    std::string arg(argv[i]);
    if (i + 1 == argc) throw std::runtime_error("Missing value for " + arg);
    if (arg == "--root")
      root = argv[++i];
    else if (arg == "--open")
      name = argv[++i];
    else if (arg == "--keys")
      keys = argv[++i];
    else if (arg == "--frame")
      frame = argv[++i];
    else
      throw std::runtime_error("Unknown argument " + arg);
  }
  if (root.empty()) throw std::runtime_error("Specify --root <draft directory>");
  writer::HostFiles files(root);
  writer::Documents docs(files);
  writer::Workspace app(docs);
  app.start(name);
  if (!name.empty() && name != app.name()) throw std::runtime_error("Cannot open " + name);
  replay(app, keys);
  if (!frame.empty()) writeFrame(app, frame);
  std::cout << app.name() << (app.dirty() ? " * " : " ") << app.notice() << "\n";
  return app.saveFailed() ? 1 : 0;
} catch (const std::exception& ex) {
  std::cerr << ex.what() << "\n";
  return 1;
}
