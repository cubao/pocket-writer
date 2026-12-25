#include <InputManager.h>
#include <esp_ota_ops.h>

#include "boot_recovery.h"
#include "test_framework.h"

namespace {
using writer::Recovery;
constexpr uint8_t back = 1 << InputManager::BTN_BACK, up = 1 << InputManager::BTN_UP;
constexpr uint8_t power = 1 << InputManager::BTN_POWER;

Recovery boot(InputManager input = {}) {
  now = 0;
  return writer::selectRecovery(input);
}

TEST(recovery, ordinary_boot_does_not_select_or_wait) {
  ota = {};
  for (uint8_t keys : {0, int(power), int(back), int(up), back | up | 2}) {
    ASSERT(boot({keys}) == Recovery::NotRequested);
    ASSERT(now <= 20);
  }
  ASSERT_EQ(ota.calls, 0);
}

TEST(recovery, release_required_and_wait_bounded) {
  ota = {};
  ASSERT(boot({back | up, 1100}) == Recovery::NotRequested);
  ASSERT(boot({back | up, 2000, 2}) == Recovery::NotRequested);
  ASSERT(boot({back | up, 2000, power}) == Recovery::NotRequested);
  ASSERT(boot({back | up, 10000}) == Recovery::NotRequested);
  ASSERT(now < 8100);
  ASSERT_EQ(ota.calls, 0);
}

TEST(recovery, boot_in_either_slot_and_allow_power_during_wake) {
  ota = {};
  ASSERT(boot({back | up | power}) == Recovery::Selected);
  ASSERT(now >= 2050);
  ASSERT(ota.requested == &slot1);
  ASSERT_EQ(ota.calls, 1);
  ota = {};
  ota.boot = ota.running = &slot1;
  ota.other = &slot0;
  ota.read = ESP_ERR_NOT_FOUND;  // Original default slot predates otadata.
  ASSERT(boot() == Recovery::Selected);
  ASSERT(ota.requested == &slot0);
  ASSERT_EQ(ota.calls, 1);
}

TEST(recovery, ambiguous_or_unusable_slots_are_skipped) {
  ota = {};
  ota.other = nullptr;
  ASSERT(boot() == Recovery::Unavailable);
  ota.other = &slot0;
  ASSERT(boot() == Recovery::Unavailable);
  const esp_partition_t unexpected{0x800000, 18};
  ota.other = &unexpected;
  ASSERT(boot() == Recovery::Unavailable);
  ota.other = &slot1;
  ota.boot = &slot1;  // Already booted by fallback, don't retry that image.
  ASSERT(boot() == Recovery::Unavailable);
  ota.boot = &slot0;
  for (auto state : {ESP_OTA_IMG_ABORTED, ESP_OTA_IMG_INVALID, ESP_OTA_IMG_PENDING_VERIFY}) {
    ota.state = state;
    ASSERT(boot() == Recovery::Unavailable);
  }
  ota.state = ESP_OTA_IMG_VALID;
  ota.read = ESP_ERR_NOT_FOUND;
  ASSERT(boot() == Recovery::Unavailable);
  ota.read = -1;
  ASSERT(boot() == Recovery::Unavailable);
  ASSERT_EQ(ota.calls, 0);
}

TEST(recovery, idf_validation_failure_does_not_request_restart) {
  ota = {};
  ota.select = -1;
  ASSERT(boot() == Recovery::Unavailable);
  ASSERT_EQ(ota.calls, 1);
  ASSERT(ota.requested == &slot1);
}

TEST(trial, reset_returns_to_crosspoint_until_explicitly_kept) {
  for (bool reverse : {false, true}) {
    ota = {};
    if (reverse) {
      ota.running = ota.boot = &slot1;
      ota.other = &slot0;
    }
    const auto* writerSlot = ota.running;
    ASSERT(writer::armFirstBoot(false) == writer::Trial::Armed);
    ASSERT(ota.boot == ota.other && ota.running == writerSlot);
    ASSERT_EQ(ota.calls, 1);
    ota.state = ESP_OTA_IMG_NEW;
    ASSERT(writer::keepWriter());
    ASSERT(ota.boot == writerSlot);
    ASSERT_EQ(ota.calls, 2);
    ASSERT(writer::armFirstBoot(true) == writer::Trial::Normal);
    ASSERT_EQ(ota.calls, 2);
  }
}

TEST(trial, never_auto_select_unknown_invalid_or_ambiguous_images) {
  ota = {};
  ota.project = nullptr;
  ASSERT(writer::armFirstBoot(false) == writer::Trial::Normal);
  ota.project = "crosspoint-reader-other";
  ASSERT(writer::armFirstBoot(false) == writer::Trial::Normal);
  ota.project = "crosspoint-reader";
  ota.state = ESP_OTA_IMG_ABORTED;
  ASSERT(writer::armFirstBoot(false) == writer::Trial::Normal);
  ota.state = ESP_OTA_IMG_VALID;
  ota.appCount = 3;
  ASSERT(writer::armFirstBoot(false) == writer::Trial::Normal);
  ota.appCount = 2;
  ota.boot = ota.other;
  ASSERT(writer::armFirstBoot(false) == writer::Trial::Unavailable);
  ASSERT_EQ(ota.calls, 0);
}

TEST(trial, check_return_code_and_actual_boot_selection) {
  ota = {};
  ota.select = -1;
  ASSERT(writer::armFirstBoot(false) == writer::Trial::Unavailable);
  ASSERT(!writer::keepWriter());
  ota.select = ESP_OK;
  ota.updateSelection = false;
  ASSERT(writer::armFirstBoot(false) == writer::Trial::Unavailable);
  ota.updateSelection = true;
  ASSERT(writer::armFirstBoot(false) == writer::Trial::Armed);
  ota.select = -1;
  ASSERT(!writer::keepWriter());
  ASSERT(ota.boot == ota.other);
  ota.select = ESP_OK;
  ota.updateSelection = false;
  ASSERT(!writer::keepWriter());
  ASSERT(ota.boot == ota.other);
}

TEST(trial, require_fresh_press_after_startup_or_retry) {
  using writer::Choice;
  writer::TrialButtons gate;
  now = 0;
  InputManager keys{1 << InputManager::BTN_CONFIRM};
  ASSERT(gate.poll(keys) == Choice::Wait);
  keys.pressed = 0;
  keys.pending = true;
  ASSERT(gate.poll(keys) == Choice::Wait);
  keys.pending = false;
  ASSERT(gate.poll(keys) == Choice::Wait);
  keys.pressed = 1 << InputManager::BTN_CONFIRM;
  ASSERT(gate.poll(keys) == Choice::Keep);
  ASSERT(gate.poll(keys) == Choice::Wait);
  keys.pressed = 0;
  ASSERT(gate.poll(keys) == Choice::Wait);
  keys.pressed = back;
  ASSERT(gate.poll(keys) == Choice::Return);
}
}  // namespace
