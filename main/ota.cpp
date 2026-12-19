#include "ota.h"
#include "cJSON.h"
#include "esp_app_desc.h"
#include "esp_app_format.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>
#include <new>
#include <string>

namespace ota {
namespace {
constexpr const char *TAG = "ota";
// A rolling release that CI refreshes with update.json and the app image.
constexpr const char *FeedUrl =
    "https://github.com/baodiep/fw_ESP32_S3/releases/download/ota/update.json";
constexpr int Chunk = 4096;
using desk::Upgrade;

std::mutex guard; // shown and url
desk::UpdateView shown{};
std::string url;
std::atomic_uint rev{};
std::atomic_bool working{}; // one check, download or upload at a time
httpd_handle_t server;

void set(Upgrade state, int percent = 0) {
    std::lock_guard<std::mutex> lock(guard);
    if (shown.state != state || shown.percent != percent) {
        shown.state = state;
        shown.percent = uint8_t(percent);
        ++rev;
    }
}
void setLatest(const char *version) {
    std::lock_guard<std::mutex> lock(guard);
    snprintf(shown.latest, sizeof shown.latest, "%s", version);
    ++rev;
}
void restartSoon() {
    static esp_timer_handle_t timer;
    esp_timer_create_args_t args{};
    args.callback = [](void *) { esp_restart(); };
    args.name = "reboot";
    if (timer || esp_timer_create(&args, &timer) == ESP_OK)
        esp_timer_start_once(timer, 2000 * 1000);
}
// "0.5.0" or "v0.5.0", compared field by field.
bool newer(const char *candidate, const char *running) {
    int a[3]{}, b[3]{};
    sscanf(candidate + (*candidate == 'v'), "%d.%d.%d", &a[0], &a[1], &a[2]);
    sscanf(running + (*running == 'v'), "%d.%d.%d", &b[0], &b[1], &b[2]);
    return std::lexicographical_compare(b, b + 3, a, a + 3);
}

// Takes an app image, or a full flash image (bootloader, partition table,
// app) and skips to its app. Only firmware with this project name is taken;
// esp_ota_end() checks the image hash and chip before anything boots it.
class Writer {
    uint8_t head[512];
    int have = 0;
    uint32_t skip = 0;
    bool merged = false, started = false, ended = false;
    esp_ota_handle_t handle{};
    const esp_partition_t *target{};

  public:
    Upgrade error = Upgrade::Failed;
    char version[32]{};
    ~Writer() {
        if (started && !ended)
            esp_ota_abort(handle);
    }
    bool begin() {
        uint32_t magic;
        memcpy(&magic, head + sizeof(esp_image_header_t) + sizeof(esp_image_segment_header_t),
               sizeof magic);
        if (magic != ESP_APP_DESC_MAGIC_WORD) {
            auto first = esp_partition_find_first(ESP_PARTITION_TYPE_APP,
                                                  ESP_PARTITION_SUBTYPE_APP_OTA_0, nullptr);
            if (merged || head[0] != ESP_IMAGE_HEADER_MAGIC || !first || first->address < sizeof head) {
                error = Upgrade::BadFile;
                return false;
            }
            merged = true; // a full image built with the same partition table
            skip = first->address - sizeof head;
            have = 0;
            return true;
        }
        esp_app_desc_t desc;
        memcpy(&desc, head + sizeof(esp_image_header_t) + sizeof(esp_image_segment_header_t),
               sizeof desc);
        if (strncmp(desc.project_name, esp_app_get_description()->project_name,
                    sizeof desc.project_name)) {
            error = Upgrade::BadFile;
            return false;
        }
        snprintf(version, sizeof version, "%.*s", int(sizeof desc.version), desc.version);
        target = esp_ota_get_next_update_partition(nullptr);
        if (!target || esp_ota_begin(target, OTA_WITH_SEQUENTIAL_WRITES, &handle) != ESP_OK)
            return false;
        started = true;
        return esp_ota_write(handle, head, have) == ESP_OK;
    }
    bool feed(const uint8_t *p, int n) {
        while (n > 0) {
            if (skip) {
                int k = int(std::min<uint32_t>(skip, n));
                skip -= k, p += k, n -= k;
            } else if (!started) {
                int k = std::min(n, int(sizeof head) - have);
                memcpy(head + have, p, k);
                have += k, p += k, n -= k;
                if (have == int(sizeof head) && !begin())
                    return false;
            } else {
                if (esp_ota_write(handle, p, n) != ESP_OK)
                    return false;
                n = 0;
            }
        }
        return true;
    }
    Upgrade finish() {
        if (!started)
            return Upgrade::BadFile;
        ended = true;
        esp_err_t err = esp_ota_end(handle);
        if (err == ESP_ERR_OTA_VALIDATE_FAILED)
            return Upgrade::BadFile;
        if (err != ESP_OK || esp_ota_set_boot_partition(target) != ESP_OK)
            return Upgrade::Failed;
        ESP_LOGI(TAG, "v%s written to %s", version, target->label);
        return Upgrade::Done;
    }
};

// Opens `address` for reading, following GitHub's redirect to its file host.
esp_http_client_handle_t fetch(const char *address, int64_t &length) {
    esp_http_client_config_t c{};
    c.url = address;
    c.crt_bundle_attach = esp_crt_bundle_attach;
    c.timeout_ms = 15000;
    c.buffer_size = Chunk; // signed redirect URLs are long
    c.buffer_size_tx = Chunk;
    c.user_agent = "fw_ESP32_S3";
    auto h = esp_http_client_init(&c);
    for (int i = 0; h && i < 6; ++i) {
        if (esp_http_client_open(h, 0) != ESP_OK)
            break;
        length = esp_http_client_fetch_headers(h);
        int status = esp_http_client_get_status_code(h);
        if (status == 200)
            return h;
        if (status != 301 && status != 302 && status != 303 && status != 307 && status != 308) {
            ESP_LOGW(TAG, "HTTP %d", status);
            break;
        }
        esp_http_client_flush_response(h, nullptr);
        if (esp_http_client_set_redirection(h) != ESP_OK)
            break;
    }
    if (h)
        esp_http_client_cleanup(h);
    return nullptr;
}

void checkTask(void *) {
    int64_t length = 0;
    auto h = fetch(FeedUrl, length);
    Upgrade result = Upgrade::NoServer;
    if (h) {
        char body[1024];
        int n = 0, r;
        while (n < int(sizeof body) - 1 && (r = esp_http_client_read(h, body + n, sizeof body - 1 - n)) > 0)
            n += r;
        body[n] = 0;
        esp_http_client_cleanup(h);
        cJSON *json = cJSON_Parse(body);
        auto version = cJSON_GetStringValue(cJSON_GetObjectItem(json, "version"));
        auto address = cJSON_GetStringValue(cJSON_GetObjectItem(json, "url"));
        if (version && address && !strncmp(address, "https://", 8)) {
            setLatest(version);
            {
                std::lock_guard<std::mutex> lock(guard);
                url = address;
            }
            result = newer(version, esp_app_get_description()->version) ? Upgrade::Available
                                                                         : Upgrade::Latest;
        }
        cJSON_Delete(json);
    }
    set(result);
    working = false;
    vTaskDelete(nullptr);
}

void installTask(void *) {
    std::string address;
    {
        std::lock_guard<std::mutex> lock(guard);
        address = url;
    }
    set(Upgrade::Downloading);
    int64_t length = 0, got = 0;
    auto h = fetch(address.c_str(), length);
    std::unique_ptr<uint8_t[]> buffer(new (std::nothrow) uint8_t[Chunk]);
    Upgrade result = Upgrade::NoServer;
    if (h && buffer) {
        auto w = std::make_unique<Writer>();
        int n;
        bool ok = true;
        while (ok && (n = esp_http_client_read(h, (char *)buffer.get(), Chunk)) > 0) {
            ok = w->feed(buffer.get(), n);
            got += n;
            if (length > 0)
                set(Upgrade::Downloading, int(got * 100 / length));
        }
        if (!ok)
            result = w->error;
        else if (n < 0 || (length > 0 && got != length))
            result = Upgrade::Failed;
        else
            result = w->finish();
    }
    if (h)
        esp_http_client_cleanup(h);
    set(result);
    if (result == Upgrade::Done)
        restartSoon();
    else
        working = false;
    vTaskDelete(nullptr);
}

bool claim() {
    bool expected = false;
    return working.compare_exchange_strong(expected, true);
}

esp_err_t page(httpd_req_t *r) {
    static const char *html =
        "<!doctype html><meta charset=utf-8><meta name=viewport content='width=device-width'>"
        "<title>Cập nhật firmware</title>"
        "<body style='font:17px sans-serif;max-width:30em;margin:2em auto;padding:0 1em'>"
        "<h2>Cập nhật firmware</h2><p>Đang chạy: v%s</p>"
        "<p>Chọn tệp .bin tải từ GitHub Releases: bản đầy đủ <b>FNK0104N-ST77922-…bin</b> "
        "hoặc bản ứng dụng <b>fw_ESP32_S3.bin</b>. Cấu hình và Wi-Fi được giữ nguyên.</p>"
        "<p><input type=file id=f accept=.bin></p><p><button id=b>Tải lên mạch</button></p>"
        "<progress id=p max=100 value=0 style='width:100%%'></progress><p id=m></p><script>"
        "b.onclick=()=>{const x=f.files[0];if(!x)return;b.disabled=true;"
        "const r=new XMLHttpRequest();r.open('POST','/update');"
        "r.upload.onprogress=e=>{p.value=e.loaded*100/e.total;m.textContent='Đang gửi '+(p.value|0)+'%%'};"
        "r.onload=()=>{m.textContent=r.responseText;b.disabled=r.status==200};"
        "r.onerror=()=>{m.textContent='Mất kết nối với mạch';b.disabled=false};r.send(x)}"
        "</script>";
    char body[2048];
    snprintf(body, sizeof body, html, esp_app_get_description()->version);
    httpd_resp_set_type(r, "text/html; charset=utf-8");
    return httpd_resp_sendstr(r, body);
}

esp_err_t upload(httpd_req_t *r) {
    httpd_resp_set_type(r, "text/plain; charset=utf-8");
    if (!claim()) {
        httpd_resp_set_status(r, "409 Conflict");
        return httpd_resp_sendstr(r, "Mạch đang bận cập nhật. Thử lại sau.");
    }
    set(Upgrade::Receiving);
    std::unique_ptr<uint8_t[]> buffer(new (std::nothrow) uint8_t[Chunk]);
    auto w = std::make_unique<Writer>();
    size_t total = r->content_len, got = 0;
    int timeouts = 0;
    bool ok = buffer != nullptr && total > 0;
    while (ok && got < total) {
        int n = httpd_req_recv(r, (char *)buffer.get(), std::min<size_t>(Chunk, total - got));
        if (n == HTTPD_SOCK_ERR_TIMEOUT && ++timeouts < 5)
            continue;
        if (n <= 0)
            break;
        timeouts = 0;
        ok = w->feed(buffer.get(), n);
        got += n;
        set(Upgrade::Receiving, int(got * 100 / total));
    }
    Upgrade result = !ok ? w->error : got != total ? Upgrade::Failed : w->finish();
    set(result);
    if (result == Upgrade::Done) {
        restartSoon();
        return httpd_resp_sendstr(r, "Xong. Mạch đang khởi động lại vào bản mới.");
    }
    working = false;
    httpd_resp_set_status(r, "400 Bad Request");
    return httpd_resp_sendstr(r, result == Upgrade::BadFile
                                     ? "Tệp không phải firmware của mạch này. Bản cũ vẫn chạy."
                                     : "Ghi không thành công. Bản cũ vẫn chạy.");
}

void localAddress(char *out, size_t cap) {
    esp_netif_ip_info_t ip{};
    auto netif = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    if (netif && esp_netif_get_ip_info(netif, &ip) == ESP_OK && ip.ip.addr)
        snprintf(out, cap, "http://" IPSTR, IP2STR(&ip.ip));
    else
        out[0] = 0;
}
} // namespace

void confirm() {
    esp_ota_mark_app_valid_cancel_rollback();
}

void check() {
    if (!claim())
        return;
    set(Upgrade::Checking);
    if (xTaskCreate(checkTask, "ota-check", 8192, nullptr, 3, nullptr) != pdPASS) {
        set(Upgrade::NoServer);
        working = false;
    }
}

void install() {
    if (!claim())
        return;
    if (xTaskCreate(installTask, "ota-get", 8192, nullptr, 3, nullptr) != pdPASS) {
        set(Upgrade::Failed);
        working = false;
    }
}

void serve(bool on) {
    if (on == (server != nullptr))
        return;
    if (!on) {
        if (working)
            return; // an upload may still be arriving
        httpd_stop(server);
        server = nullptr;
    } else {
        httpd_config_t c = HTTPD_DEFAULT_CONFIG();
        c.stack_size = 8192; // the upload handler writes flash
        c.recv_wait_timeout = 10;
        if (httpd_start(&server, &c) != ESP_OK) {
            server = nullptr;
            return;
        }
        httpd_uri_t get{}, post{};
        get.uri = "/", get.method = HTTP_GET, get.handler = page;
        post.uri = "/update", post.method = HTTP_POST, post.handler = upload;
        httpd_register_uri_handler(server, &get);
        httpd_register_uri_handler(server, &post);
    }
    std::lock_guard<std::mutex> lock(guard);
    if (server)
        localAddress(shown.address, sizeof shown.address);
    else
        shown.address[0] = 0;
    ++rev;
}

unsigned revision() {
    return rev;
}

void snapshot(desk::UpdateView &view) {
    std::lock_guard<std::mutex> lock(guard);
    view = shown;
    snprintf(view.running, sizeof view.running, "%s", esp_app_get_description()->version);
}
} // namespace ota
