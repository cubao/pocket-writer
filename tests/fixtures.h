#pragma once

#include <stdlib.h>
#include <unistd.h>
#include <filesystem>
#include <fstream>
#include <stdexcept>

#include "host_files.h"

namespace test {
struct Temp {
  std::filesystem::path path;
  Temp() {
    auto pattern = (std::filesystem::temp_directory_path() / "writer-test-XXXXXX").string();
    if (!mkdtemp(pattern.data())) throw std::runtime_error("mkdtemp");
    path = pattern;
  }
  ~Temp() { std::filesystem::remove_all(path); }
  void put(const std::string& file, std::string_view bytes) {
    std::ofstream out(path / file, std::ios::binary);
    out << bytes;
    if (!out) throw std::runtime_error("fixture write failed");
  }
  std::string get(const std::string& file) const {
    std::ifstream in(path / file, std::ios::binary);
    if (!in) throw std::runtime_error("missing " + file);
    return {std::istreambuf_iterator<char>(in), {}};
  }
};

struct FaultFiles : writer::HostFiles {
  using HostFiles::HostFiles;
  bool truncate = false;
  bool failWrite = false;
  bool failPublish = false;
  bool failRestore = false;
  bool failCleanup = false;
  bool create(const std::string& name, std::string_view bytes) override {
    if (failWrite) return false;
    return HostFiles::create(name, truncate ? bytes.substr(0, 1) : bytes);
  }
  bool move(const std::string& from, const std::string& to) override {
    if (failPublish && from.find(".pw-new") != std::string::npos) return false;
    if (failRestore && from.find(".pw-old") != std::string::npos) return false;
    return HostFiles::move(from, to);
  }
  bool remove(const std::string& name) override { return !failCleanup && HostFiles::remove(name); }
};
struct Fixture {
  Temp tmp;
  FaultFiles files{tmp.path};
  writer::Documents docs{files};
};
}  // namespace test
