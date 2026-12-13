#include <algorithm>
#include "network.h"
#include "driver/usb_serial_jtag.h"
#include "driver/usb_serial_jtag_vfs.h"
#include "esp_crt_bundle.h"
#include "esp_event.h"
#include "esp_http_client.h"
#include "esp_sntp.h"
#include "esp_wifi.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "nvs_flash.h"
#include "cJSON.h"
#include <atomic>
#include <cstring>
#include <strings.h>
#include <ctime>

namespace net {
struct Settings {
    char ssid[33], password[64], url[256], token[129];
};
static Settings cfg{};
static std::atomic_bool linkUp{};
bool connected() {
    return linkUp;
}
bool configured() {
    return cfg.url[0] && cfg.token[0];
}
static void event(void *, esp_event_base_t base, int32_t id, void *) {
    if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP)
        linkUp = true;
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED)
        linkUp = false;
}
static bool store(const char *line) {
    cJSON *root = cJSON_Parse(line);
    if (!root)
        return false;
    Settings val{};
    auto field = [root](const char *name, auto &dest) {
        auto p = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(root, name));
        if (!p || strlen(p) >= sizeof dest || strpbrk(p, "\r\n"))
            return false;
        strcpy(dest, p);
        return true;
    };
    bool ok = field("ssid", val.ssid) && field("password", val.password) && field("url", val.url) &&
              field("token", val.token) && *val.ssid && (!*val.password || strlen(val.password) >= 8) &&
              ((!*val.url && !*val.token) || (!strncmp(val.url, "https://", 8) && strlen(val.url) > 8 &&
                                              !strpbrk(val.url, " @#") && strlen(val.token) >= 24));
    cJSON_Delete(root);
    nvs_handle_t h;
    if (!ok || nvs_open("desk", NVS_READWRITE, &h) != ESP_OK)
        return false;
    ok = nvs_set_blob(h, "config", &val, sizeof val) == ESP_OK && nvs_commit(h) == ESP_OK;
    nvs_close(h);
    return ok;
}
static void console(void *) {
    usb_serial_jtag_driver_config_t conf{};
    conf.rx_buffer_size = 2048;
    conf.tx_buffer_size = 512;
    if (!usb_serial_jtag_is_driver_installed() && usb_serial_jtag_driver_install(&conf) != ESP_OK) {
        ESP_LOGE("desk", "USB setup failed");
        vTaskDelete(nullptr);
        return;
    }
    usb_serial_jtag_vfs_use_driver();
    char line[1536] = {};
    size_t n = 0;
    for (;;) {
        char c;
        if (usb_serial_jtag_read_bytes(&c, 1, pdMS_TO_TICKS(200)) != 1)
            continue;
        if (c == '\r')
            continue;
        if (c != '\n') {
            if (n < sizeof line)
                line[n++] = c;
            continue;
        }
        if (!n)
            continue;
        bool ok = false;
        if (n < sizeof line) {
            line[n] = 0;
            ok = store(line);
        }
        memset(line, 0, sizeof line);
        n = 0;
        const char *reply = ok ? "DESK_OK\n" : "DESK_ERROR\n";
        usb_serial_jtag_write_bytes(reply, strlen(reply), pdMS_TO_TICKS(500));
        if (ok) {
            vTaskDelay(pdMS_TO_TICKS(800));
            esp_restart();
        }
    }
}
static void reconnect(void *) {
    for (;;) {
        if (!linkUp)
            esp_wifi_connect();
        vTaskDelay(pdMS_TO_TICKS(10000));
    }
}
void setup() {
    ESP_ERROR_CHECK(nvs_flash_init());
    nvs_handle_t h;
    if (nvs_open("desk", NVS_READONLY, &h) == ESP_OK) {
        size_t size = sizeof cfg;
        if (nvs_get_blob(h, "config", &cfg, &size) != ESP_OK || size != sizeof cfg)
            cfg = {};
        nvs_close(h);
    }
    if (xTaskCreate(console, "config", 6144, nullptr, 3, nullptr) != pdPASS)
        abort();
    if (!cfg.ssid[0])
        return;
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();
    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&init));
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    ESP_ERROR_CHECK(
        esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED, event, nullptr));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, event, nullptr));
    wifi_config_t wifi{};
    memcpy(wifi.sta.ssid, cfg.ssid, strlen(cfg.ssid));
    memcpy(wifi.sta.password, cfg.password, strlen(cfg.password));
    wifi.sta.threshold.authmode = *cfg.password ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wifi));
    ESP_ERROR_CHECK(esp_wifi_start());
    esp_sntp_setoperatingmode(SNTP_OPMODE_POLL);
    esp_sntp_setservername(0, "pool.ntp.org");
    esp_sntp_init();
    if (xTaskCreate(reconnect, "wifi-retry", 3072, nullptr, 2, nullptr) != pdPASS)
        abort();
}

int ask(char *pcm, int bytes, char *result, int capacity) {
    // HTTPS only. Do not follow redirects with a device credential.
    if (!linkUp || !configured() || time(nullptr) < 1704067200)
        return 0;
    esp_http_client_config_t h{};
    h.url = cfg.url;
    h.method = HTTP_METHOD_POST;
    h.timeout_ms = 45000;
    h.crt_bundle_attach = esp_crt_bundle_attach;
    h.disable_auto_redirect = true;
    bool rawAudio = false;
    h.user_data = &rawAudio;
    h.event_handler = [](esp_http_client_event_t *evt) -> esp_err_t {
        if (evt->event_id == HTTP_EVENT_ON_HEADER && evt->header_key && evt->header_value &&
            !strcasecmp(evt->header_key, "Content-Type")) {
            *static_cast<bool *>(evt->user_data) =
                !strcasecmp(evt->header_value, "application/octet-stream");
        }
        return ESP_OK;
    };
    auto client = esp_http_client_init(&h);
    if (!client)
        return 0;
    char auth[144];
    snprintf(auth, sizeof auth, "Bearer %s", cfg.token);
    auto transfer = [&]() -> int {
        if (esp_http_client_set_header(client, "Authorization", auth) ||
            esp_http_client_set_header(client, "Content-Type", "application/octet-stream") ||
            esp_http_client_open(client, bytes))
            return 0;
        auto started = esp_timer_get_time();
        for (int n = 0; n < bytes;) {
            int w = esp_http_client_write(client, pcm + n, std::min(4096, bytes - n));
            if (w <= 0 || esp_timer_get_time() - started > 60000000)
                return 0;
            n += w;
        }
        int64_t total = esp_http_client_fetch_headers(client);
        if (!rawAudio || esp_http_client_get_status_code(client) != 200 || total <= 0 ||
            total > capacity || total % 2)
            return 0;
        int used = 0;
        while (used < total) {
            int n = esp_http_client_read(client, result + used, std::min(4096, int(total) - used));
            if (n <= 0 || esp_timer_get_time() - started > 90000000)
                return 0;
            used += n;
        }
        return esp_http_client_is_complete_data_received(client) ? used : 0;
    };
    int size = transfer();
    esp_http_client_cleanup(client);
    return size;
}
} // namespace net
