#include <array>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>
#include <stdexcept>
#include <thread>

#include "host_files.h"
#include "screen.h"
#include "sync_server.h"

namespace {
using namespace writer;

uint32_t milliseconds() {
  using namespace std::chrono;
  return duration_cast<std::chrono::milliseconds>(steady_clock::now().time_since_epoch()).count();
}

int serve(Documents& docs, const std::string& value) {
  size_t end;
  unsigned long port = std::stoul(value, &end);
  if (end != value.size() || port > 65535) throw std::runtime_error("Expected port 0 to 65535");
  const char* env = std::getenv("WRITER_TOKEN");
  std::string token = env ? env : "";
  bool generate = token.empty();
  if (generate) {
    std::random_device random;
    for (int i = 0; i < 12; ++i) token += "ABCDEFGHJKLMNPQRSTUVWXYZ23456789"[random() % 32];
  }
  SyncServer server(docs);
  if (!server.start(port, token, milliseconds())) throw std::runtime_error("Cannot start local server");
  std::cout << "http://127.0.0.1:" << server.port() << std::endl;
  if (generate) std::cout << "WRITER_TOKEN=" << token << std::endl;
  for (;;) {
    server.poll(milliseconds());
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
}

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
  std::string root, name, keys, frame, port;
  for (int i = 1; i < argc; ++i) {
    std::string arg(argv[i]);
    if (i + 1 == argc) throw std::runtime_error("Missing value for " + arg);
    if (arg == "--root")
      root = argv[++i];
    else if (arg == "--serve")
      port = argv[++i];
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
  if (!port.empty()) {
    if (!keys.empty() || !name.empty() || !frame.empty())
      throw std::runtime_error("Separate serve and key replay");
    return serve(docs, port);
  }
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
