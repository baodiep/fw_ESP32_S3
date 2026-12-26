#include "storage.h"
#include "nvs.h"
#include "esp_log.h"

namespace storage {
static nvs_handle_t handle;
bool load(desk::Schedule &schedule) {
    // NVS initialization is shared with network.cpp. Never erase on read errors.
    if (nvs_open("desk", NVS_READWRITE, &handle) != ESP_OK)
        return false;
    desk::Saved saved{};
    size_t length = sizeof saved;
    auto err = nvs_get_blob(handle, "schedule_v2", &saved, &length);
    if (err == ESP_ERR_NVS_NOT_FOUND)
        return true;
    if (err != ESP_OK || length != sizeof saved || !saved.valid()) {
        ESP_LOGE("storage", "Invalid schedule, original retained");
        return false;
    }
    schedule.restore(saved);
    return true;
}
bool commit(desk::Schedule &schedule) {
    if (!schedule.dirty)
        return true;
    const auto &data = schedule.data;
    if (!data.valid() || nvs_set_blob(handle, "schedule_v2", &data, sizeof data) != ESP_OK ||
        nvs_commit(handle) != ESP_OK) {
        ESP_LOGE("storage", "Cannot save schedule");
        return false;
    }
    schedule.dirty = false;
    return true;
}
void loadExtras(desk::Extras &extras) {
    desk::Extras saved{};
    size_t length = sizeof saved;
    if (nvs_get_blob(handle, "extras", &saved, &length) == ESP_OK && length == sizeof saved && saved.valid())
        extras = saved;
}
bool saveExtras(const desk::Extras &extras) {
    return nvs_set_blob(handle, "extras", &extras, sizeof extras) == ESP_OK && nvs_commit(handle) == ESP_OK;
}
void loadPicks(info::Picks &picks) {
    info::Picks saved{};
    size_t length = sizeof saved;
    if (nvs_get_blob(handle, "picks", &saved, &length) == ESP_OK && length == sizeof saved && saved.valid())
        picks = saved;
}
bool savePicks(const info::Picks &picks) {
    return nvs_set_blob(handle, "picks", &picks, sizeof picks) == ESP_OK && nvs_commit(handle) == ESP_OK;
}
} // namespace storage
