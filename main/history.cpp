#include "history.h"
#include "driver/usb_serial_jtag.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "nvs.h"
#include "esp_log.h"
#include <atomic>
#include <cstring>
#include <cstdio>

namespace history {
// At most three short, opt-in, single-line UTF-8 entries. Never store PCM.
static std::atomic_bool active{};
static nvs_handle_t db;
static SemaphoreHandle_t mutex;
static const char *keys[] = {"item0", "item1", "item2"};
static uint8_t head;
static bool available;
bool enabled() {
    return active;
}
void init() {
    mutex = xSemaphoreCreateMutex();
    if (!mutex || nvs_open("history", NVS_READWRITE, &db) != ESP_OK)
        return;
    uint8_t flag = 0;
    if (nvs_get_u8(db, "head", &head) != ESP_OK || head >= 3)
        head = 0;
    active = nvs_get_u8(db, "active", &flag) == ESP_OK && flag == 1;
    available = true;
}
void remember(const char *json, size_t size) {
    if (!available || !active || !size || size > 768)
        return;
    for (size_t i = 0; i < size; i++)
        if ((unsigned char)json[i] < 32)
            return;
    if (xSemaphoreTake(mutex, pdMS_TO_TICKS(100)) != pdTRUE)
        return;
    if (active) {
        uint8_t next = (head + 1) % 3;
        if (nvs_set_blob(db, keys[head], json, size) == ESP_OK &&
            nvs_set_u8(db, "head", next) == ESP_OK && nvs_commit(db) == ESP_OK)
            head = next;
        else
            ESP_LOGW("history", "Could not save entry");
    }
    xSemaphoreGive(mutex);
}
static bool send(const char *text) {
    int bytes = strlen(text);
    return usb_serial_jtag_write_bytes(text, bytes, pdMS_TO_TICKS(1000)) == bytes;
}
bool command(const char *line) {
    if (strncmp(line, "HISTORY ", 8))
        return false;
    if (!available || xSemaphoreTake(mutex, pdMS_TO_TICKS(500)) != pdTRUE) {
        send("HISTORY_ERROR\n");
        return true;
    }
    const char *op = line + 8;
    bool ok = false;
    if (!strcmp(op, "ON") || !strcmp(op, "OFF")) {
        bool on = !strcmp(op, "ON");
        ok = nvs_set_u8(db, "active", on) == ESP_OK && nvs_commit(db) == ESP_OK;
        if (ok)
            active = on;
    } else if (!strcmp(op, "CLEAR")) {
        ok = true;
        for (auto key : keys) {
            auto e = nvs_erase_key(db, key);
            if (e != ESP_OK && e != ESP_ERR_NVS_NOT_FOUND)
                ok = false;
        }
        if (nvs_commit(db) != ESP_OK)
            ok = false;
    } else if (!strcmp(op, "SHOW")) {
        ok = send(active ? "HISTORY_ON\n" : "HISTORY_OFF\n");
        for (int i = 0; i < 3 && ok; i++) {
            char entry[770]{};
            size_t length = 768;
            auto e = nvs_get_blob(db, keys[(head + i) % 3], entry, &length);
            if (e == ESP_ERR_NVS_NOT_FOUND)
                continue;
            if (e != ESP_OK) {
                ok = false;
                break;
            }
            entry[length] = '\n';
            ok = send("ENTRY ") && send(entry);
        }
    }
    xSemaphoreGive(mutex);
    send(ok ? "HISTORY_OK\n" : "HISTORY_ERROR\n");
    return true;
}
} // namespace history
