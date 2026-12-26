#include <Arduino.h>
#include <BoardConfig.h>
#include <InputManager.h>
#include <PowerManager.h>
#include <Preferences.h>
#include <SDCardManager.h>
#include <SPI.h>
#include <XteinkDetect.h>
#include <driver/gpio.h>
#include <esp_app_desc.h>
#include <esp_system.h>

#include <cstring>
#include <string_view>

#include "boot_recovery.h"
#include "device.h"
#include "sd_files.h"
#include "x4_panel.h"

namespace {
using namespace writer;
constexpr auto pins = BoardConfig::XTEINK_X4.display;
constexpr auto latch = static_cast<gpio_num_t>(BoardConfig::XTEINK_X4.power.latch0);
constexpr uint32_t holdMs = 1200;
// New default on upgrade, without modifying the old firmware's preference.
constexpr const char* layoutKey = "layoutV2";
InputManager buttons;
SdFiles files;
Documents docs(files);
Device device(docs);
Trial trial = Trial::Normal;
TrialButtons trialButtons;
bool mounted = false, displayReady = false;
bool ignorePower = true, slept = false, wasConnected = false;
std::string lastFile, lastScheme, lastLayout;
uint16_t lastCursor = 0;
Device::Mode lastMode = Device::Mode::Writing;
uint32_t checked = 0;

void memory(const char* event) {
  Serial.printf("[X4] %s heap=%u largest=%u minimum=%u stack=%u\n", event, ESP.getFreeHeap(),
                ESP.getMaxAllocHeap(), ESP.getMinFreeHeap(),
                static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr)));
}

bool acceptedBuild() {
  Preferences prefs;
  if (!prefs.begin("pocket-writer", true)) return false;
  const auto& build = esp_app_get_description()->app_elf_sha256;
  uint8_t saved[sizeof(build)]{};
  const bool match = prefs.getBytesLength("accepted") == sizeof(saved) &&
                     prefs.getBytes("accepted", saved, sizeof(saved)) == sizeof(saved) &&
                     std::memcmp(build, saved, sizeof(saved)) == 0;
  prefs.end();
  return match;
}

void showTrial(bool retry = false) {
  auto screen = panel::acquire();
  screen.begin("口袋写字机", "首次启动");
  screen.row(2, retry ? "无法保存启动选择，请重试或返回。" : "存储卡已就绪。是否保留写字机？");
  screen.row(5, "确认前重启将回到 CrossPoint。");
  screen.row(7, "以后切回：按住返回和上翻开机，");
  screen.row(8, "保持约 2 秒后松开所有按键。");
  screen.footer("返回  回到 CrossPoint", "确认  保留写字机");
  panel::present(true);
}

void trialInput() {
  const auto choice = trialButtons.poll(buttons);
  if (choice == Choice::Return) {
    panel::finish();
    SdMan.shutdown();
    esp_restart();
  }
  if (choice != Choice::Keep) return;
  if (!keepWriter()) return showTrial(true);
  trial = Trial::Normal;
  // A missing marker only repeats the confirmation page on the next boot.
  const auto& build = esp_app_get_description()->app_elf_sha256;
  Preferences prefs;
  if (prefs.begin("pocket-writer", false)) {
    prefs.putBytes("accepted", build, sizeof(build));
    prefs.end();
  }
}

void remember(bool sleeping = false) {
  const auto& app = device.app();
  // Keep cursor writes off the typing path. Changing files clears the old
  // bookmark, and a clean sleep saves the actual Unicode scalar position.
  const uint16_t cursor = sleeping ? app.cursor() : (app.name() == lastFile ? lastCursor : 0);
  if (lastFile == app.name() && lastScheme == app.scheme() && lastLayout == app.layout() &&
      cursor == lastCursor)
    return;
  Preferences prefs;
  if (!prefs.begin("pocket-writer", false)) return;
  auto store = [&](const char* key, std::string& old, const std::string& value) {
    if (old == value) return;
    if (value.empty() ? (!prefs.isKey(key) || prefs.remove(key)) : prefs.putString(key, value.c_str()))
      old = value;
  };
  if (cursor != lastCursor && prefs.putUShort("cursor", cursor)) lastCursor = cursor;
  store("last", lastFile, app.name());
  store("ime", lastScheme, app.scheme());
  store(layoutKey, lastLayout, app.layout());
  prefs.end();
}

void mount() {
  mounted = files.begin();
  if (!mounted) {
    auto s = panel::acquire();
    s.begin("口袋写字机", "存储卡不可用");
    s.row(3, "请检查 microSD 卡和 /Writer 目录。");
    s.row(5, "请使用 FAT32 或 exFAT 格式的存储卡。");
    s.footer("按确认键重试", "长按电源键休眠");
    panel::present(true);
    return;
  }
  Preferences prefs;
  if (prefs.begin("pocket-writer", false)) {
    lastFile = prefs.getString("last", "").c_str();
    lastCursor = prefs.getUShort("cursor", 0);
    lastScheme = prefs.getString("ime", "full").c_str();
    lastLayout = prefs.getString(layoutKey, "").c_str();
    if (lastLayout.empty()) {
      // Carry over an explicit non-default legacy layout. Once a layout is
      // selected here even QWERTY survives subsequent boots and updates.
      const auto legacy = prefs.getString("layout", "");
      if (legacy != "qwerty") lastLayout = legacy.c_str();
    }
    prefs.end();
  }
  device.begin(lastFile, lastScheme, lastLayout, lastCursor);
  memory("writing");
  if (trial == Trial::Armed) showTrial();
}

void sleepDevice() {
  using Power = freeink::PowerManager;
  if (!Power::armPowerButtonWakeup()) {
    if (mounted) device.sleepFailed();
    return;
  }
  if (mounted) {
    remember(true);
    auto screen = panel::acquire();
    device.paint(screen);
    panel::present(true);
  } else if (displayReady) {
    auto screen = panel::acquire();
    screen.begin("口袋写字机");
    screen.row(5, "按电源键唤醒");
    panel::present(true);
  }
  Power::waitForPowerButtonRelease();
  if (displayReady) panel::sleep();
  SdMan.shutdown();
  SPI.end();
  Serial.flush();
  Serial.end();
  // Match CrossMux's C3 Xteink battery-latch shutdown after all card I/O.
  gpio_hold_dis(latch);
  gpio_set_direction(latch, GPIO_MODE_OUTPUT);
  gpio_set_level(latch, 0);
  gpio_hold_en(latch);
  Power::powerDownRailsForSleep();
  Power::deepSleep();
}

void input(uint32_t now) {
  buttons.update();
  using I = InputManager;
  // Ignore the power press used to boot or wake. A long hold fires once.
  if (ignorePower) {
    if (!buttons.isPressed(I::BTN_POWER) && !buttons.isDebouncePending()) ignorePower = false;
  } else if (buttons.isPressed(I::BTN_POWER) && buttons.getPowerButtonHeldTime() >= holdMs && !slept) {
    slept = true;
    if (mounted)
      device.button(Button::Sleep, now);
    else
      sleepDevice();
  } else if (buttons.wasReleased(I::BTN_POWER)) {
    if (mounted && !slept)
      device.button(buttons.getPowerButtonHeldTime() >= holdMs ? Button::Sleep : Button::Menu, now);
    slept = false;
  }
  if (!mounted) {
    if (displayReady && buttons.wasPressed(I::BTN_CONFIRM)) mount();
    return;
  }
  constexpr Button actions[] = {Button::Back,  Button::Confirm, Button::Left,
                                Button::Right, Button::Up,      Button::Down};
  static_assert(I::BTN_BACK == 0 && I::BTN_CONFIRM == 1 && I::BTN_LEFT == 2 && I::BTN_RIGHT == 3 &&
                I::BTN_UP == 4 && I::BTN_DOWN == 5);
  for (size_t i = 0; i < std::size(actions); ++i)
    if (buttons.wasPressed(i)) device.button(actions[i], now);
}
}  // namespace

void setup() {
  BoardConfig::holdPowerRails();
  Serial.begin(115200);
  buttons.begin();
  const auto recovery = writer::selectRecovery(buttons);
  if (recovery == writer::Recovery::Selected) esp_restart();
  trial = writer::armFirstBoot(acceptedBuild());
  freeink::applyXteinkDisplayController();
  SPI.begin(pins.sclk, BoardConfig::ACTIVE.sd.miso, pins.mosi, pins.cs);
  displayReady = writer::panel::begin();
  memory("panel");
  if (displayReady) {
    if (recovery == writer::Recovery::Unavailable || trial == writer::Trial::Unavailable) {
      Serial.println("[X4] recovery unavailable");
      auto screen = writer::panel::acquire();
      screen.begin("口袋写字机");
      screen.row(4, "无法切换系统，继续启动写字机。");
      writer::panel::present(true);
      delay(2000);
    }
    mount();
  } else {
    Serial.println("[X4] no 800x480 framebuffer");
  }
}

void loop() {
  using namespace writer;
  if (mounted && trial == Trial::Armed) {
    trialInput();
    delay(10);
    return;
  }
  const auto now = millis();
  // The menus and :layout / :ime change preferences only on confirmation.
  // Both views point to static names, so previewing a row never writes NVS.
  const std::string_view previousLayout = device.app().layout();
  const std::string_view previousScheme = device.app().scheme();
  input(now);
  if (!mounted || trial == Trial::Armed) {
    delay(10);
    return;
  }
  device.tick(now);
  if (wasConnected != device.connected()) {
    wasConnected = device.connected();
    memory(wasConnected ? "linked" : "unlinked");
  }
  if (device.mode() == Device::Mode::Sleep) {
    sleepDevice();
    return;
  }
  if (lastMode != device.mode() || previousLayout != device.app().layout() ||
      previousScheme != device.app().scheme() || now - checked >= 5000) {
    if (lastMode != device.mode()) memory(device.mode() == Device::Mode::Sharing ? "wifi" : "transition");
    lastMode = device.mode();
    checked = now;
    remember();
  }
  if (!panel::busy() && device.changed()) {
    auto screen = panel::acquire();
    panel::present(device.paint(screen));
  }
  delay(device.mode() == Device::Mode::Sharing ? 2 : 5);
}
