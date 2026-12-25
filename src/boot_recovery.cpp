#include "boot_recovery.h"

#include <InputManager.h>
#include <esp_ota_ops.h>

#include <cstring>

namespace writer {
namespace {
// FreeInk RecoveryBoot's Back + Up are on separate ADC ladders on the X4.
// Allow the power key during wake, then require release before restarting.
// This also prevents two copies of the writer from switching back and forth.
bool heldAndReleased(InputManager& buttons) {
  constexpr unsigned chord = (1u << InputManager::BTN_BACK) | (1u << InputManager::BTN_UP);
  constexpr unsigned power = 1u << InputManager::BTN_POWER;
  auto keys = [&]() { return buttons.getState() & ~power; };
  // Discard the first ADC reading. No multi-second delay on an ordinary boot.
  buttons.getState();
  delay(10);
  for (unsigned i = 0; i < 150; ++i) {
    if (keys() != chord) return false;
    delay(10);
  }
  unsigned released = 0;
  for (unsigned i = 0; i < 650; ++i) {
    const auto state = buttons.getState();
    if (state & ~(chord | power)) return false;
    released = state == 0 ? released + 1 : 0;
    if (released >= 6) return true;
    delay(10);
  }
  return false;
}
bool selected(const esp_partition_t* partition) {
  const auto* boot = esp_ota_get_boot_partition();
  return partition && boot && boot->address == partition->address;
}

const esp_partition_t* alternate(const esp_partition_t* running) {
  if (!running || esp_ota_get_app_partition_count() != 2) return nullptr;
  const auto* other = esp_ota_get_next_update_partition(running);
  if (!other || other->address == running->address) return nullptr;
  constexpr auto first = ESP_PARTITION_SUBTYPE_APP_OTA_0;
  constexpr auto second = ESP_PARTITION_SUBTYPE_APP_OTA_1;
  if (!((running->subtype == first && other->subtype == second) ||
        (running->subtype == second && other->subtype == first)))
    return nullptr;

  esp_ota_img_states_t state;
  const auto result = esp_ota_get_state_partition(other, &state);
  // The initial default slot can predate the first otadata record.
  if (result == ESP_OK) {
    if (state != ESP_OTA_IMG_VALID && state != ESP_OTA_IMG_UNDEFINED && state != ESP_OTA_IMG_NEW)
      return nullptr;
  } else if (result != ESP_ERR_NOT_FOUND || other->subtype != first) {
    return nullptr;
  }
  return other;
}

bool selectApp(const esp_partition_t* app) {
  // IDF verifies the app before selecting it. Never write raw otadata, erase
  // an app, or install a file left on the card by another firmware.
  return app && esp_ota_set_boot_partition(app) == ESP_OK && selected(app);
}

bool isCrossPoint(const esp_partition_t* partition) {
  esp_app_desc_t desc{};
  return partition && esp_ota_get_partition_description(partition, &desc) == ESP_OK &&
         std::strncmp(desc.project_name, "crosspoint-reader", sizeof(desc.project_name)) == 0;
}
}  // namespace

Recovery selectRecovery(InputManager& buttons) {
  if (!heldAndReleased(buttons)) return Recovery::NotRequested;
  const auto* running = esp_ota_get_running_partition();
  return selected(running) && selectApp(alternate(running)) ? Recovery::Selected : Recovery::Unavailable;
}

Trial armFirstBoot(bool alreadyAccepted) {
  if (alreadyAccepted) return Trial::Normal;
  const auto* running = esp_ota_get_running_partition();
  if (!selected(running)) return Trial::Unavailable;
  const auto* other = alternate(running);
  // Do not automatically switch a standalone USB install to an unknown image.
  if (!isCrossPoint(other)) return Trial::Normal;
  return selectApp(other) ? Trial::Armed : Trial::Unavailable;
}

bool keepWriter() {
  const auto* running = esp_ota_get_running_partition();
  const auto* other = alternate(running);
  return selected(other) && isCrossPoint(other) && selectApp(running);
}

Choice TrialButtons::poll(InputManager& buttons) {
  buttons.update();
  if (buttons.isDebouncePending()) return Choice::Wait;
  if (buttons.getState() == 0) released_ = true;
  if (!released_) return Choice::Wait;
  if (buttons.wasPressed(InputManager::BTN_BACK)) return Choice::Return;
  if (buttons.wasPressed(InputManager::BTN_CONFIRM)) {
    released_ = false;
    return Choice::Keep;
  }
  return Choice::Wait;
}
}  // namespace writer
