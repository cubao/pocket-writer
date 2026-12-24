#pragma once

#include "storage.h"

namespace writer {
// One nonblocking, close-after-response HTTP connection at a time. The main
// loop owns both the server and the card. A slow client cannot stall buttons.
class SyncServer {
 public:
  explicit SyncServer(Documents& docs);
  ~SyncServer();
  SyncServer(const SyncServer&) = delete;
  SyncServer& operator=(const SyncServer&) = delete;

  // Host builds bind only to 127.0.0.1. The X4 enables its AP before start.
  bool start(uint16_t port, std::string token, uint32_t now);
  void stop();
  void poll(uint32_t now);
  uint16_t port() const { return port_; }
  uint32_t lastActivity() const { return lastActivity_; }
  size_t downloads() const { return downloads_; }
  size_t uploads() const { return uploads_; }

 private:
  struct Client;
  Documents& docs_;
  int listener_ = -1;
  uint16_t port_ = 0;
  std::unique_ptr<Client> client_;
  std::string token_;
  uint32_t lastActivity_ = 0;
  size_t downloads_ = 0, uploads_ = 0;
};
}  // namespace writer
