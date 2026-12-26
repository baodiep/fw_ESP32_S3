#include "feed.h"
#include "network.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/task.h"
#include <atomic>
#include <ctime>
#include <mutex>

namespace feed {
namespace {
constexpr const char *TAG = "feed";
constexpr int64_t fresh = 15 * 60, again = 30; // seconds until the next try
std::mutex guard; // the two below
info::Weather sky{};
info::Money money{};
std::atomic_uint rev{};
std::atomic_bool busy{}, now{};
int64_t skyTried = -fresh, moneyTried = -fresh; // used by tick() only
int skyCity = -1;
struct Job {
    bool weather;
    int city;
} job;

int64_t uptime() {
    return esp_timer_get_time() / 1000000;
}
// Empty when the service did not answer with 200.
std::string get(const std::string &url) {
    std::string text;
    esp_http_client_config_t c{};
    c.url = url.c_str();
    c.timeout_ms = 12000;
    c.crt_bundle_attach = esp_crt_bundle_attach;
    c.buffer_size = 2048;
    c.buffer_size_tx = 1024;
    auto client = esp_http_client_init(&c);
    if (!client)
        return text;
    if (esp_http_client_open(client, 0) == ESP_OK && esp_http_client_fetch_headers(client) >= 0 &&
        esp_http_client_get_status_code(client) == 200) {
        char buffer[1024];
        int n;
        while ((n = esp_http_client_read(client, buffer, sizeof buffer)) > 0 && text.size() + n <= 32768)
            text.append(buffer, n);
        if (n)
            text.clear(); // broken off, or far too long
    }
    esp_http_client_cleanup(client);
    if (text.empty())
        ESP_LOGW(TAG, "No answer from %.40s", url.c_str());
    return text;
}
void loadWeather(int city) {
    info::Weather next{};
    next.city = int8_t(city);
    const bool ok = info::readWeather(get(info::weatherUrl(city)), next);
    next.state = info::Load::Ready;
    next.time = time(nullptr);
    std::lock_guard<std::mutex> lock(guard);
    if (ok)
        sky = next;
    else
        sky.state = info::Load::Failed;
}
// Each service on its own: what does not answer keeps its last value.
void loadMoney() {
    info::Money next;
    {
        std::lock_guard<std::mutex> lock(guard);
        next = money;
    }
    const bool rates = info::readRates(get("https://open.er-api.com/v6/latest/USD"), next);
    bool all = rates;
    if (rates)
        all = info::readSjc(get("https://sjc.com.vn/GoldPrice/Services/PriceService.ashx"), next);
    all = info::readPrice(get("https://api.gold-api.com/price/XAU"), info::GoldWorld, next) && all;
    all = info::readPrice(get("https://api.gold-api.com/price/BTC"), info::Bitcoin, next) && all;
    next.state = all ? info::Load::Ready : info::Load::Failed;
    if (rates)
        next.time = time(nullptr);
    std::lock_guard<std::mutex> lock(guard);
    money = next;
}
void run(void *) {
    if (job.weather)
        loadWeather(job.city);
    else
        loadMoney();
    ++rev;
    busy = false;
    vTaskDeleteWithCaps(nullptr);
}
} // namespace

void tick(bool weather, int city, bool prices) {
    if ((!weather && !prices) || busy || !net::connected() || !net::clockSet())
        return;
    const int64_t t = uptime();
    {
        std::lock_guard<std::mutex> lock(guard);
        const auto state = weather ? sky.state : money.state;
        const int64_t age = t - (weather ? skyTried : moneyTried);
        if (!now && !(weather && city != skyCity) && age < (state == info::Load::Failed ? again : fresh))
            return;
        now = false;
        if (weather) {
            if (city != skyCity)
                sky = {}; // not the last city's weather under this one's name
            skyTried = t, skyCity = city;
            sky.state = info::Load::Busy;
        } else {
            moneyTried = t;
            money.state = info::Load::Busy;
        }
    }
    ++rev;
    busy = true;
    job = {weather, city};
    // The stack is in PSRAM, as this task never writes to flash.
    if (xTaskCreateWithCaps(run, "feed", 12288, nullptr, 3, nullptr, MALLOC_CAP_SPIRAM) != pdPASS) {
        std::lock_guard<std::mutex> lock(guard);
        (weather ? sky.state : money.state) = info::Load::Failed;
        busy = false;
    }
}
void refresh() {
    now = true;
}
unsigned revision() {
    return rev;
}
void snapshot(info::Weather &w, info::Money &m) {
    std::lock_guard<std::mutex> lock(guard);
    w = sky, m = money;
}
} // namespace feed
