#pragma once

// Host substitute for the IDF calls made in src/boot_recovery.cpp.
constexpr int ESP_OK = 0, ESP_ERR_NOT_FOUND = 1;
constexpr int ESP_PARTITION_SUBTYPE_APP_OTA_0 = 16, ESP_PARTITION_SUBTYPE_APP_OTA_1 = 17;
enum esp_ota_img_states_t {
  ESP_OTA_IMG_NEW,
  ESP_OTA_IMG_PENDING_VERIFY,
  ESP_OTA_IMG_VALID,
  ESP_OTA_IMG_INVALID,
  ESP_OTA_IMG_ABORTED,
  ESP_OTA_IMG_UNDEFINED
};
struct esp_partition_t {
  unsigned address;
  int subtype;
};

inline const esp_partition_t slot0{0x10000, ESP_PARTITION_SUBTYPE_APP_OTA_0};
inline const esp_partition_t slot1{0x650000, ESP_PARTITION_SUBTYPE_APP_OTA_1};
inline struct FakeOta {
  const esp_partition_t* running = &slot0;
  const esp_partition_t* boot = &slot0;
  const esp_partition_t* other = &slot1;
  const esp_partition_t* requested = nullptr;
  esp_ota_img_states_t state = ESP_OTA_IMG_VALID;
  int read = ESP_OK, select = ESP_OK;
  int calls = 0;
} ota;

inline auto esp_ota_get_running_partition() {
  return ota.running;
}
inline auto esp_ota_get_boot_partition() {
  return ota.boot;
}
inline auto esp_ota_get_next_update_partition(const esp_partition_t*) {
  return ota.other;
}
inline int esp_ota_get_state_partition(const esp_partition_t*, esp_ota_img_states_t* state) {
  *state = ota.state;
  return ota.read;
}
inline int esp_ota_set_boot_partition(const esp_partition_t* partition) {
  ++ota.calls;
  ota.requested = partition;
  return ota.select;
}
