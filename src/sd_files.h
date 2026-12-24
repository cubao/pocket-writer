#pragma once

#include "storage.h"

namespace writer {
class SdFiles final : public Files {
 public:
  bool begin();
  bool visit(const Visitor& visitor) override;
  bool exists(const std::string& name) override;
  Error stream(const std::string& name, const Receiver& receive) override;
  bool create(const std::string& name, std::string_view bytes) override;
  bool move(const std::string& from, const std::string& to) override;
  bool remove(const std::string& name) override;
  bool discard(const std::string& extra, const std::string& keep) override;
};
}  // namespace writer
