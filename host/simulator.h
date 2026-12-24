#pragma once

#include <SDL.h>

#include <array>
#include <memory>

#include "device.h"

namespace writer::host {
class Simulator {
 public:
  explicit Simulator(Documents& documents);
  bool step(uint32_t now);
  const Device& device() const { return device_; }

 private:
  void clearKeys();
  void key(const SDL_KeyboardEvent& event);
  void draw();

  Device device_;
  std::array<uint8_t, 8> report_{};
  std::array<uint8_t, Screen::bytes> pixels_{};
  std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> window_{nullptr, SDL_DestroyWindow};
  std::unique_ptr<SDL_Renderer, decltype(&SDL_DestroyRenderer)> renderer_{nullptr, SDL_DestroyRenderer};
  std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)> texture_{nullptr, SDL_DestroyTexture};
};
}  // namespace writer::host
