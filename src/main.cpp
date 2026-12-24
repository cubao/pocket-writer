#include <Arduino.h>
#include <BleKeyboardHost.h>
#include <BoardConfig.h>
#include <FreeInkDisplay.h>
#include <InputManager.h>
#include <PowerManager.h>
#include <SDCardManager.h>
#include <SPI.h>
#include <XteinkDetect.h>

namespace {
constexpr auto pins = BoardConfig::XTEINK_X4.display;
freeink::FreeInkDisplay panel(pins.sclk, pins.mosi, pins.cs, pins.dc, pins.rst, pins.busy);
InputManager buttons;
}  // namespace

void setup() {
  BoardConfig::holdPowerRails();
  Serial.begin(115200);
  freeink::applyXteinkDisplayController();
  SPI.begin(pins.sclk, BoardConfig::ACTIVE.sd.miso, pins.mosi, pins.cs);
  buttons.begin();
  const bool mounted = SdMan.begin();
  panel.begin();
  Serial.printf("[X4] panel=%s sd=%d heap=%u\n", panel.getControllerName(), mounted, ESP.getFreeHeap());
  if (mounted && BleKbd.begin("Pocket Writer")) {
    BleKbd.armBondedReconnect(freeink::PickPolicy::First, nullptr);
  }
}

void loop() {
  buttons.update();
  BleKbd.poll();
  delay(5);
}
