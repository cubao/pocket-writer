#include "simulator.h"

#include <algorithm>
#include <stdexcept>

#include "local_radios.h"

namespace writer::host {
namespace {
void check(bool ok) {
  if (!ok) throw std::runtime_error(SDL_GetError());
}
}  // namespace

Simulator::Simulator(Documents& documents) : device_(documents) {
  SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "nearest");
  window_.reset(SDL_CreateWindow("Pocket Writer · X4 模拟器", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                 Screen::width, Screen::height,
                                 SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI));
  check(window_ != nullptr);
  renderer_.reset(SDL_CreateRenderer(window_.get(), -1, SDL_RENDERER_SOFTWARE));
  check(renderer_ != nullptr);
  check(SDL_RenderSetLogicalSize(renderer_.get(), Screen::width, Screen::height) == 0);
  texture_.reset(SDL_CreateTexture(renderer_.get(), SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING,
                                   Screen::width, Screen::height));
  check(texture_ != nullptr);
  radios = {};
  radios.desktop = true;
  device_.begin({}, "full", "qwerty");
}

void Simulator::clearKeys() {
  report_ = {};
  radios.reports.release();
}

void Simulator::key(const SDL_KeyboardEvent& event) {
  if (event.repeat) return;  // Repeat is synthesized by the X4 keyboard decoder.
  const bool down = event.type == SDL_KEYDOWN;
  const int code = event.keysym.scancode;
  constexpr Button buttons[] = {Button::Back, Button::Confirm, Button::Left, Button::Right,
                                Button::Up,   Button::Down,    Button::Menu, Button::Sleep};
  if (code >= SDL_SCANCODE_F3 && code <= SDL_SCANCODE_F10) {
    if (down) device_.button(buttons[code - SDL_SCANCODE_F3], radios.now);
    return;
  }
  if (device_.mode() != Device::Mode::Writing) {
    if (down && code == SDL_SCANCODE_ESCAPE) device_.button(Button::Back, radios.now);
    return;
  }
  // SDL scancodes from the Keyboard/Keypad page are the actual HID usages.
  // Exercise the same rollover, modifier taps, layouts and shortcut logic.
  static_assert(SDL_SCANCODE_A == 4 && SDL_SCANCODE_LCTRL == 224);
  if (code >= SDL_SCANCODE_LCTRL && code <= SDL_SCANCODE_RGUI) {
    const uint8_t mask = 1u << (code - SDL_SCANCODE_LCTRL);
    if (down)
      report_[0] |= mask;
    else
      report_[0] &= ~mask;
  } else if (code >= SDL_SCANCODE_A && code <= SDL_SCANCODE_EXSEL) {
    auto first = report_.begin() + 2;
    auto slot = std::find(first, report_.end(), code);
    if (down && slot == report_.end()) slot = std::find(first, report_.end(), 0);
    if (slot == report_.end()) return;
    *slot = down ? code : 0;
  } else {
    return;
  }
  radios.reports.feed(report_.data(), report_.size(), radios.now);
}

void Simulator::draw() {
  if (device_.changed()) {
    Screen screen(pixels_.data());
    device_.paint(screen);
    void* data;
    int pitch;
    check(SDL_LockTexture(texture_.get(), nullptr, &data, &pitch) == 0);
    for (int y = 0; y < Screen::height; ++y) {
      auto* line = reinterpret_cast<uint32_t*>(static_cast<uint8_t*>(data) + pitch * y);
      const auto* row = pixels_.data() + y * (Screen::width / 8);
      for (int x = 0; x < Screen::width; ++x)
        line[x] = row[x / 8] & (128 >> (x % 8)) ? 0xffffffff : 0xff000000;
    }
    SDL_UnlockTexture(texture_.get());
  }
  check(SDL_RenderClear(renderer_.get()) == 0);
  check(SDL_RenderCopy(renderer_.get(), texture_.get(), nullptr, nullptr) == 0);
  SDL_RenderPresent(renderer_.get());
}

bool Simulator::step(uint32_t now) {
  radios.now = now;
  SDL_Event event;
  bool repaint = false;
  while (SDL_PollEvent(&event)) {
    if (event.type == SDL_QUIT) {
      // Closing the window follows the checked sleep path, including a veto
      // when the card write failed or the IME still holds uncommitted text.
      device_.button(Button::Sleep, now);
    } else if (event.type == SDL_KEYDOWN || event.type == SDL_KEYUP) {
      key(event.key);
    } else if (event.type == SDL_WINDOWEVENT) {
      if (event.window.event == SDL_WINDOWEVENT_FOCUS_LOST) clearKeys();
      repaint = true;
    }
    device_.tick(now);
  }
  device_.tick(now);
  if (device_.mode() == Device::Mode::Sleep) return false;
  if (device_.mode() != Device::Mode::Writing) clearKeys();
  if (repaint || device_.changed()) draw();
  return true;
}
}  // namespace writer::host
