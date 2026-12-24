#pragma once

#include <BleKeyboardHost.h>

#include "screen.h"

namespace writer {
// Pairing is entirely operable with the X4's physical keys.
class KeyboardPanel {
 public:
  bool begin();
  bool end();
  bool tick(Workspace& app);
  void open();
  void key(const std::string& key);
  void draw(Screen& screen) const;
  bool visible() const { return page_ != State::Closed; }
  bool connected() const { return linked_; }

 private:
  enum class State { Closed, Scanning, List, Linking, Linked, Forget, Disconnecting, Failed };
  void scan();
  void collect();
  void close();
  void fail(std::string message);
  struct Peer {
    uint8_t index = 0;
    bool saved = false;
    const char* address() const;
    const char* name() const;
  };
  Peer peers_[freeink::BleKeyboardHost::kMaxDiscovered + freeink::BleKeyboardHost::kMaxBonds]{};
  size_t count_ = 0, selected_ = 0;
  State page_ = State::Closed;
  bool linked_ = false;
  std::string target_, forget_, code_, error_;
};
}  // namespace writer
