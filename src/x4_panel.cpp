#include "x4_panel.h"

#include <Arduino.h>
#include <BoardConfig.h>
#include <FreeInkDisplay.h>

namespace writer::panel {
namespace {
using Display = freeink::FreeInkDisplay;
constexpr auto pins = BoardConfig::XTEINK_X4.display;
Display display(pins.sclk, pins.mosi, pins.cs, pins.dc, pins.rst, pins.busy);
bool pending = false;
uint32_t triggered = 0;
}  // namespace

bool begin() {
  display.begin();
  Serial.printf("[X4] display=%s\n", display.getControllerName());
  return display.getDisplayWidth() == Screen::width && display.getDisplayHeight() == Screen::height &&
         display.getFrameBuffer();
}

// The X4 shares SPI between the display and SD. Finish before starting a
// storage transaction, sleeping or modifying the borrowed framebuffer.
void finish() {
  if (!pending) return;
  display.waitRefreshComplete();
  pending = false;
}

bool busy() {
  // Let the SDK's bounded BUSY wait handle a stuck pin.
  if (pending && display.refreshBusy() && millis() - triggered < 3500) return true;
  finish();
  return false;
}

Screen acquire() {
  finish();
  return Screen(display.getFrameBuffer());
}

void present(bool clean) {
  if (clean) {
    display.displayBuffer(Display::FULL_REFRESH, true);
  } else {
    // No 48 KB shadow. The port re-seeds RED in displayFinish().
    display.triggerDisplay(Display::FAST_REFRESH, true);
    pending = true;
    triggered = millis();
  }
}

void sleep() {
  finish();
  display.deepSleep();
}
}  // namespace writer::panel
