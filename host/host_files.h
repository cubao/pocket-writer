#pragma once

#include <filesystem>

#include "storage.h"

namespace writer {
class HostFiles : public Files {
 public:
  explicit HostFiles(std::filesystem::path root);
  bool visit(const Visitor& visitor) override;
  bool exists(const std::string& name) override;
  Error stream(const std::string& name, const Receiver& receive) override;
  bool create(const std::string& name, std::string_view bytes) override;
  bool move(const std::string& from, const std::string& to) override;
  bool remove(const std::string& name) override;

 private:
  std::filesystem::path root_;
};
}  // namespace writer
