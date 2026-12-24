#pragma once

#include "screen.h"
#include "sync_server.h"

namespace writer {
class Hotspot {
 public:
  explicit Hotspot(Documents& docs) : server_(docs) {}
  bool begin();
  bool poll(uint32_t now);
  bool idle(uint32_t now) const { return now - server_.lastActivity() >= 10 * 60 * 1000; }
  bool end();
  void draw(Screen& screen) const;

 private:
  SyncServer server_;
  std::string ssid_, password_, token_, url_;
  uint32_t lastPaint_ = 0;
  size_t shown_ = 0;
  bool connected_ = false;
};
}  // namespace writer
