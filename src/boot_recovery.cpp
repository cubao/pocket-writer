#include "boot_recovery.h"

#include <InputManager.h>
#include <esp_ota_ops.h>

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
}  // namespace

Recovery selectRecovery(InputManager& buttons) {
  if (!heldAndReleased(buttons)) return Recovery::NotRequested;
  const auto* running = esp_ota_get_running_partition();
  const auto* boot = esp_ota_get_boot_partition();
  if (!running || !boot || boot->address != running->address) return Recovery::Unavailable;
  const auto* other = esp_ota_get_next_update_partition(running);
  if (!other || other->address == running->address) return Recovery::Unavailable;
  constexpr auto first = ESP_PARTITION_SUBTYPE_APP_OTA_0;
  constexpr auto second = ESP_PARTITION_SUBTYPE_APP_OTA_1;
  if (!((running->subtype == first && other->subtype == second) ||
        (running->subtype == second && other->subtype == first)))
    return Recovery::Unavailable;

  esp_ota_img_states_t state;
  const auto result = esp_ota_get_state_partition(other, &state);
  // The initial default slot can predate the first otadata record.
  if (result == ESP_OK) {
    if (state != ESP_OTA_IMG_VALID && state != ESP_OTA_IMG_UNDEFINED && state != ESP_OTA_IMG_NEW)
      return Recovery::Unavailable;
  } else if (result != ESP_ERR_NOT_FOUND || other->subtype != first) {
    return Recovery::Unavailable;
  }
  // IDF verifies the app before selecting it. Never write raw otadata, erase
  // an app, or install a file left on the card by another firmware.
  return esp_ota_set_boot_partition(other) == ESP_OK ? Recovery::Selected : Recovery::Unavailable;
}
}  // namespace writer
