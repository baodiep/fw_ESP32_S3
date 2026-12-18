#include <algorithm>
#include "network.h"
#include "history.h"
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
#include <mutex>
#include <strings.h>
#include <ctime>
#include <sys/time.h>
#include "schedule.h"

namespace net {
struct Settings {
    char ssid[33], password[64], url[256], token[129];
};
// `cfg` holds the saved network. SSID and password change at runtime only
// after a join from the Wi-Fi page succeeds; URL and token never do.
static Settings cfg{};
static std::mutex guard;
static std::atomic_bool linkUp{}, synchronized{}, ready{}, scanning{}, scanDone{}, trial{}, trialOk{};
static std::atomic<desk::Link> state{desk::Link::Off};
static std::atomic<desk::Outcome> outcome{desk::Outcome::None};
static std::atomic_int lastReason{}, failures{};
static std::atomic_uint rev{};
static std::atomic<int64_t> trialSince{}, nextTry{}, scanSince{};
static char trialSsid[33], trialPass[64];
static desk::Network found[desk::networkSlots];
static int foundCount;
static int64_t nowMs() {
    return esp_timer_get_time() / 1000;
}
static void changed() {
    rev.fetch_add(1);
}
unsigned revision() {
    return rev.load();
}
bool clockSet() {
    return synchronized.load();
}
static bool setClock(const char *line) {
    char *end = nullptr;
    auto t = strtoll(line, &end, 10);
    if (!end || *end || !desk::trusted(t))
        return false;
    timeval tv{t, 0};
    if (settimeofday(&tv, nullptr))
        return false;
    synchronized = true;
    return true;
}
bool connected() {
    return linkUp;
}
bool configured() {
    return cfg.url[0] && cfg.token[0];
}
static void startClock() {
    static bool started = false;
    if (!started) {
        esp_sntp_setoperatingmode(SNTP_OPMODE_POLL);
        // Several servers: some networks block one pool but not the others.
        esp_sntp_setservername(0, "pool.ntp.org");
        esp_sntp_setservername(1, "time.google.com");
        esp_sntp_setservername(2, "vn.pool.ntp.org");
        esp_sntp_set_time_sync_notification_cb([](timeval *) { synchronized = true; });
        esp_sntp_init();
        started = true;
    } else
        esp_sntp_restart();
}
static void event(void *, esp_event_base_t base, int32_t id, void *data) {
    if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        linkUp = true;
        failures = 0;
        if (trial)
            trialOk = true;
        else
            state = desk::Link::Connected;
        startClock();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        linkUp = false;
        auto reason = static_cast<wifi_event_sta_disconnected_t *>(data)->reason;
        // Leaving on purpose (switching networks or scanning) is not a failure.
        if (reason != WIFI_REASON_ASSOC_LEAVE) {
            lastReason = reason;
            ++failures;
        }
        if (!trial && state == desk::Link::Connected)
            state = desk::Link::Connecting;
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_SCAN_DONE)
        scanDone = true;
    changed();
}
static bool save(const Settings &s) {
    nvs_handle_t h;
    if (nvs_open("desk", NVS_READWRITE, &h) != ESP_OK)
        return false;
    bool ok = nvs_set_blob(h, "config", &s, sizeof s) == ESP_OK && nvs_commit(h) == ESP_OK;
    nvs_close(h);
    return ok;
}
static void apply(const char *ssid, const char *password) {
    wifi_config_t w{};
    memcpy(w.sta.ssid, ssid, strnlen(ssid, sizeof w.sta.ssid));
    memcpy(w.sta.password, password, strnlen(password, sizeof w.sta.password - 1));
    w.sta.threshold.authmode = *password ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
    // Several access points may share a name: join the strongest.
    w.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;
    w.sta.sort_method = WIFI_CONNECT_AP_BY_SIGNAL;
    if (esp_wifi_set_config(WIFI_IF_STA, &w) != ESP_OK)
        ESP_LOGW("wifi", "Cannot apply network settings");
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
    ok = ok && save(val);
    memset(&val, 0, sizeof val);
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
        bool ok = false, clockOnly = false;
        if (n < sizeof line) {
            line[n] = 0;
            if (history::command(line)) {
                memset(line, 0, sizeof line);
                n = 0;
                continue;
            }
            clockOnly = !strncmp(line, "CLOCK ", 6);
            ok = clockOnly ? setClock(line + 6) : store(line);
        }
        memset(line, 0, sizeof line);
        n = 0;
        const char *reply = ok ? (clockOnly ? "CLOCK_OK\n" : "DESK_OK\n") : "DESK_ERROR\n";
        usb_serial_jtag_write_bytes(reply, strlen(reply), pdMS_TO_TICKS(500));
        if (ok && !clockOnly) {
            vTaskDelay(pdMS_TO_TICKS(800));
            esp_restart();
        }
    }
}
static void collect() {
    static wifi_ap_record_t records[24];
    uint16_t n = sizeof records / sizeof *records;
    if (esp_wifi_scan_get_ap_records(&n, records) != ESP_OK)
        n = 0;
    esp_wifi_clear_ap_list();
    desk::Network list[desk::networkSlots];
    int count = 0;
    for (int i = 0; i < n; i++) {
        const auto &r = records[i];
        auto name = reinterpret_cast<const char *>(r.ssid);
        if (!*name)
            continue;
        int j = 0;
        while (j < count && strcmp(list[j].ssid, name))
            j++;
        if (j < count) {
            list[j].rssi = std::max(list[j].rssi, r.rssi);
            continue;
        }
        if (count == desk::networkSlots)
            continue;
        list[count] = {};
        strncpy(list[count].ssid, name, sizeof list[count].ssid - 1);
        list[count].rssi = r.rssi;
        list[count].secure = r.authmode != WIFI_AUTH_OPEN && r.authmode != WIFI_AUTH_OWE;
        count++;
    }
    std::sort(list, list + count, [](const auto &a, const auto &b) { return a.rssi > b.rssi; });
    {
        std::lock_guard<std::mutex> g(guard);
        std::copy(list, list + count, found);
        foundCount = count;
    }
    scanning = false;
    changed();
}
static void finishTrial(int64_t now) {
    if (trialOk) {
        Settings next;
        {
            std::lock_guard<std::mutex> g(guard);
            next = cfg;
            memcpy(next.ssid, trialSsid, sizeof next.ssid);
            memcpy(next.password, trialPass, sizeof next.password);
        }
        bool saved = save(next);
        if (!saved)
            ESP_LOGE("wifi", "Connected but could not save the network");
        {
            std::lock_guard<std::mutex> g(guard);
            memcpy(cfg.ssid, next.ssid, sizeof cfg.ssid);
            memcpy(cfg.password, next.password, sizeof cfg.password);
            memset(trialPass, 0, sizeof trialPass);
        }
        memset(&next, 0, sizeof next);
        state = desk::Link::Connected;
        outcome = saved ? desk::Outcome::Joined : desk::Outcome::Failed;
        trialOk = false;
        trial = false;
        changed();
        return;
    }
    int reason = lastReason;
    bool wrong = reason == WIFI_REASON_AUTH_FAIL || reason == WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT ||
                 reason == WIFI_REASON_HANDSHAKE_TIMEOUT || reason == WIFI_REASON_AUTH_EXPIRE;
    bool missing = reason == WIFI_REASON_NO_AP_FOUND ||
                   reason == WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY ||
                   reason == WIFI_REASON_NO_AP_FOUND_IN_AUTHMODE_THRESHOLD ||
                   reason == WIFI_REASON_NO_AP_FOUND_IN_RSSI_THRESHOLD;
    if (!(wrong && failures >= 2) && failures < 4 && now - trialSince < 25000) {
        if (!linkUp && now >= nextTry) {
            esp_wifi_connect();
            nextTry = now + 5000;
        }
        return;
    }
    // Go back to the network that worked before; it stays saved.
    outcome = wrong     ? desk::Outcome::WrongPassword
              : missing ? desk::Outcome::NotFound
                        : desk::Outcome::Failed;
    esp_wifi_disconnect();
    Settings old;
    {
        std::lock_guard<std::mutex> g(guard);
        old = cfg;
        memset(trialPass, 0, sizeof trialPass);
    }
    apply(old.ssid, old.password);
    state = old.ssid[0] ? desk::Link::Connecting : desk::Link::Off;
    memset(&old, 0, sizeof old);
    failures = 0;
    nextTry = now + 1000;
    trial = false;
    changed();
}
static void monitor(void *) {
    for (;;) {
        auto now = nowMs();
        if (scanDone.exchange(false))
            collect();
        if (scanning && now - scanSince > 15000) {
            scanning = false;
            changed();
        }
        if (trial)
            finishTrial(now);
        else {
            bool saved;
            {
                std::lock_guard<std::mutex> g(guard);
                saved = cfg.ssid[0] != 0;
            }
            if (saved && !linkUp && !scanning && now >= nextTry) {
                esp_wifi_connect();
                nextTry = now + 10000;
                if (state != desk::Link::Connecting) {
                    state = desk::Link::Connecting;
                    changed();
                }
            }
        }
        vTaskDelay(pdMS_TO_TICKS(200));
    }
}
bool scan() {
    if (!ready || scanning || trial)
        return false;
    // A pending connection attempt blocks scanning; the monitor retries later.
    if (!linkUp)
        esp_wifi_disconnect();
    scanning = true;
    scanSince = nowMs();
    changed();
    wifi_scan_config_t sc{};
    for (int i = 0; i < 3; i++) {
        if (esp_wifi_scan_start(&sc, false) == ESP_OK)
            return true;
        vTaskDelay(pdMS_TO_TICKS(150));
    }
    scanning = false;
    changed();
    return false;
}
bool join(const char *ssid, const char *password) {
    size_t s = strlen(ssid), p = strlen(password);
    if (!ready || trial || !s || s > 32 || p > 63 || (p && p < 8))
        return false;
    {
        std::lock_guard<std::mutex> g(guard);
        memset(trialSsid, 0, sizeof trialSsid);
        memset(trialPass, 0, sizeof trialPass);
        memcpy(trialSsid, ssid, s);
        memcpy(trialPass, password, p);
    }
    if (scanning) {
        esp_wifi_scan_stop();
        scanning = false;
    }
    failures = 0;
    lastReason = 0;
    trialOk = false;
    trialSince = nowMs();
    nextTry = nowMs() + 5000;
    outcome = desk::Outcome::Joining;
    trial = true;
    esp_wifi_disconnect();
    linkUp = false;
    apply(ssid, password);
    esp_wifi_connect();
    changed();
    return true;
}
void snapshot(desk::WifiView &v) {
    std::lock_guard<std::mutex> g(guard);
    std::copy(found, found + foundCount, v.list);
    v.count = foundCount;
    v.scanning = scanning;
    v.link = linkUp ? desk::Link::Connected : state.load();
    v.outcome = outcome;
    memcpy(v.current, cfg.ssid, sizeof v.current);
    memcpy(v.target, trialSsid, sizeof v.target);
}
void setup() {
    ESP_ERROR_CHECK(nvs_flash_init());
    history::init();
    nvs_handle_t h;
    if (nvs_open("desk", NVS_READONLY, &h) == ESP_OK) {
        size_t size = sizeof cfg;
        if (nvs_get_blob(h, "config", &cfg, &size) != ESP_OK || size != sizeof cfg)
            cfg = {};
        nvs_close(h);
    }
    if (xTaskCreate(console, "config", 8192, nullptr, 3, nullptr) != pdPASS)
        abort();
    // Start the radio even without a saved network so the Wi-Fi page can scan.
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();
    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&init));
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    ESP_ERROR_CHECK(
        esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED, event, nullptr));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_SCAN_DONE, event, nullptr));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, event, nullptr));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    if (cfg.ssid[0]) {
        apply(cfg.ssid, cfg.password);
        state = desk::Link::Connecting;
    }
    ESP_ERROR_CHECK(esp_wifi_start());
    ready = true;
    if (xTaskCreate(monitor, "wifi", 4096, nullptr, 2, nullptr) != pdPASS)
        abort();
}

int ask(char *pcm, int bytes, char *result, int capacity) {
    // HTTPS only. Do not follow redirects with a device credential.
    if (!linkUp || !configured() || !clockSet() || !desk::trusted(time(nullptr)))
        return 0;
    esp_http_client_config_t h{};
    h.url = cfg.url;
    h.method = HTTP_METHOD_POST;
    h.timeout_ms = 45000;
    h.crt_bundle_attach = esp_crt_bundle_attach;
    h.disable_auto_redirect = true;
    int format = 0;
    bool keep = history::enabled();
    h.user_data = &format;
    h.event_handler = [](esp_http_client_event_t *evt) -> esp_err_t {
        if (evt->event_id == HTTP_EVENT_ON_HEADER && evt->header_key && evt->header_value &&
            !strcasecmp(evt->header_key, "Content-Type")) {
            *static_cast<int *>(evt->user_data) =
                !strcasecmp(evt->header_value, "application/octet-stream")   ? 1
                : !strcasecmp(evt->header_value, "application/vnd.desk.pcm") ? 2
                                                                             : 0;
        }
        return ESP_OK;
    };
    auto client = esp_http_client_init(&h);
    if (!client)
        return 0;
    char auth[144];
    snprintf(auth, sizeof auth, "Bearer %s", cfg.token);
    auto transfer = [&]() -> int {
        if (keep && esp_http_client_set_header(client, "X-Desk-History", "1"))
            return 0;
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
        if (!format || esp_http_client_get_status_code(client) != 200 || total <= 0 ||
            total > capacity + 770)
            return 0;
        char entry[768]{};
        int length = 0;
        if (format == 2) {
            unsigned char prefix[2];
            if (!keep || total < 4 ||
                esp_http_client_read_response(client, reinterpret_cast<char *>(prefix), 2) != 2)
                return 0;
            length = prefix[0] * 256 + prefix[1];
            if (length <= 0 || length > 768 || length + 2 >= total ||
                esp_http_client_read_response(client, entry, length) != length)
                return 0;
            total -= 2 + length;
        }
        if (total % 2 || total > capacity)
            return 0;
        int used = 0;
        while (used < total) {
            int n = esp_http_client_read(client, result + used, std::min(4096, int(total) - used));
            if (n <= 0 || esp_timer_get_time() - started > 90000000)
                return 0;
            used += n;
        }
        if (!esp_http_client_is_complete_data_received(client))
            return 0;
        if (length)
            history::remember(entry, length);
        return used;
    };
    int size = transfer();
    esp_http_client_cleanup(client);
    return size;
}
} // namespace net
