#pragma once

#include <cstring>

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
struct esp_app_desc_t {
  char project_name[32];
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
  int appCount = 2;
  const char* project = "crosspoint-reader";
  bool updateSelection = true;
  int calls = 0;
} ota;

inline int esp_ota_get_app_partition_count() {
  return ota.appCount;
}
inline int esp_ota_get_partition_description(const esp_partition_t*, esp_app_desc_t* desc) {
  if (!ota.project) return ESP_ERR_NOT_FOUND;
  std::strncpy(desc->project_name, ota.project, sizeof(desc->project_name));
  return ESP_OK;
}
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
  if (ota.select == ESP_OK && ota.updateSelection) ota.boot = partition;
  return ota.select;
}
