#include "radio.h"
#include "stream.h"
#include "esp_aac_dec.h"
#include "esp_audio_simple_dec.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_mp3_dec.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/task.h"
#include <atomic>
#include <memory>
#include <mutex>

namespace radio {
namespace {
constexpr const char *TAG = "radio";
constexpr int Rate = 16000, Capacity = Rate * 20, Start = Rate * 2, Chunk = 4096;
using desk::Tune;

std::atomic_int wanted{-1};
std::atomic_bool held{};
std::atomic<Tune> state{Tune::Off};
std::atomic_uint rev{};
TaskHandle_t worker;

std::mutex guard; // the sample buffer below
int16_t *ring;
int head, count;  // next sample to play, samples waiting
bool flowing;     // enough was buffered to start

void set(Tune s) {
    if (state.exchange(s) != s)
        ++rev;
}
void clear() {
    std::lock_guard<std::mutex> lock(guard);
    head = count = 0;
    flowing = false;
}
bool changed(int station) {
    return held || wanted != station;
}
bool rest(int station, int ms) {
    for (; ms > 0 && !changed(station); ms -= 50)
        vTaskDelay(pdMS_TO_TICKS(50));
    return !changed(station);
}

// Waits for room, so a download runs at the speed of the music.
bool push(int station, const int16_t *pcm, int n) {
    while (n > 0) {
        if (changed(station))
            return false;
        {
            std::lock_guard<std::mutex> lock(guard);
            int tail = (head + count) % Capacity;
            int k = std::min({n, Capacity - count, Capacity - tail});
            memcpy(ring + tail, pcm, k * 2);
            count += k, pcm += k, n -= k;
        }
        if (n)
            vTaskDelay(pdMS_TO_TICKS(40));
    }
    return true;
}

// Reuses the connection between requests to the same host.
class Http {
    esp_http_client_handle_t h{};

  public:
    std::string address; // after redirects

    ~Http() {
        if (h)
            esp_http_client_cleanup(h);
    }
    bool get(const std::string &url) {
        if (!h) {
            esp_http_client_config_t c{};
            c.url = url.c_str();
            c.crt_bundle_attach = esp_crt_bundle_attach;
            c.timeout_ms = 8000;
            c.buffer_size = 2048;
            c.buffer_size_tx = 2048; // session addresses are long
            c.user_agent = "fw_ESP32_S3";
            c.keep_alive_enable = true;
            if (!(h = esp_http_client_init(&c)))
                return false;
        } else if (address.substr(0, address.find(':')) != url.substr(0, url.find(':')))
            esp_http_client_close(h); // http <-> https on the same host
        if (esp_http_client_set_url(h, url.c_str()) != ESP_OK)
            return false;
        address = url;
        bool fresh = false; // the server may have dropped an idle connection
        for (int i = 0; i < 6; i++) {
            if (esp_http_client_open(h, 0) != ESP_OK || esp_http_client_fetch_headers(h) < 0) {
                esp_http_client_close(h);
                if (fresh)
                    return false;
                fresh = true;
                continue;
            }
            int status = esp_http_client_get_status_code(h);
            if (status == 200)
                return true;
            if (status < 301 || status > 308) {
                ESP_LOGW(TAG, "HTTP %d", status);
                esp_http_client_close(h);
                return false;
            }
            esp_http_client_flush_response(h, nullptr);
            if (esp_http_client_set_redirection(h) != ESP_OK)
                return false;
            esp_http_client_close(h);
            char now[1024];
            if (esp_http_client_get_url(h, now, sizeof now) == ESP_OK)
                address = now;
        }
        return false;
    }
    int read(uint8_t *out, int n) { return esp_http_client_read(h, (char *)out, n); }
    void close() { esp_http_client_close(h); }
};

class Decoder {
    esp_audio_simple_dec_handle_t h{};
    bool layer3 = false;
    std::vector<uint8_t> out;
    stream::Resampler resampler;
    int16_t batch[256];
    int batched = 0, station;

  public:
    int errors = 0;
    bool stopped = false;

    explicit Decoder(int station) : out(8192), station(station) {}
    ~Decoder() {
        if (h)
            esp_audio_simple_dec_close(h);
    }
    // Does nothing when this kind of decoder is already open.
    bool open(bool mp3) {
        if (h && layer3 == mp3)
            return true;
        if (h)
            esp_audio_simple_dec_close(h);
        h = nullptr;
        layer3 = mp3;
        esp_audio_simple_dec_cfg_t c{};
        esp_aac_dec_cfg_t aac = ESP_AAC_DEC_CONFIG_DEFAULT();
        c.dec_type = mp3 ? ESP_AUDIO_SIMPLE_DEC_TYPE_MP3 : ESP_AUDIO_SIMPLE_DEC_TYPE_AAC;
        if (!mp3) {
            c.dec_cfg = &aac;
            c.cfg_size = sizeof aac;
        }
        return esp_audio_simple_dec_open(&c, &h) == ESP_AUDIO_ERR_OK;
    }
    bool feed(const uint8_t *data, int n) {
        esp_audio_simple_dec_raw_t raw{};
        raw.buffer = const_cast<uint8_t *>(data);
        raw.len = n;
        while (raw.len && !stopped) {
            esp_audio_simple_dec_out_t frame{};
            frame.buffer = out.data();
            frame.len = out.size();
            raw.consumed = 0;
            auto err = esp_audio_simple_dec_process(h, &raw, &frame);
            if (err == ESP_AUDIO_ERR_BUFF_NOT_ENOUGH && frame.needed_size > out.size() &&
                frame.needed_size <= 65536) {
                out.resize(frame.needed_size);
                continue;
            }
            if (err != ESP_AUDIO_ERR_OK) {
                // A damaged frame: find the next one in later data.
                esp_audio_simple_dec_reset(h);
                return ++errors < 20;
            }
            if (frame.decoded_size) {
                errors = 0;
                esp_audio_simple_dec_info_t info{};
                esp_audio_simple_dec_get_info(h, &info);
                if (info.bits_per_sample != 16 || !info.channel || !info.sample_rate)
                    return false;
                if (resampler.inputRate() != int(info.sample_rate))
                    ESP_LOGI(TAG, "%u Hz, %u channels", unsigned(info.sample_rate), info.channel);
                resampler.set(info.sample_rate, info.channel);
                resampler.feed((int16_t *)out.data(), frame.decoded_size / 2 / info.channel,
                               [this](int16_t y) {
                                   batch[batched++] = y;
                                   if (batched == int(sizeof batch / 2)) {
                                       batched = 0;
                                       if (!stopped && !push(station, batch, sizeof batch / 2))
                                           stopped = true;
                                   }
                               });
            } else if (!raw.consumed)
                break;
            raw.len -= std::min(raw.len, raw.consumed);
            raw.buffer += raw.consumed;
        }
        return !stopped;
    }
};

void live(int station, const char *url) {
    auto http = std::make_unique<Http>();
    auto decoder = std::make_unique<Decoder>(station);
    std::vector<uint8_t> chunk(Chunk);
    if (!decoder->open(true) || !http->get(url))
        return;
    int n;
    while (!changed(station) && (n = http->read(chunk.data(), Chunk)) > 0)
        if (!decoder->feed(chunk.data(), n))
            return;
}

void hls(int station, const char *url) {
    auto http = std::make_unique<Http>();
    auto decoder = std::make_unique<Decoder>(station);
    stream::TsAudio ts;
    std::vector<uint8_t> chunk(Chunk);
    std::string list = url;
    long long next = -1;
    int64_t progress = esp_timer_get_time();
    while (!changed(station)) {
        std::string text;
        int n;
        if (!http->get(list))
            return;
        while (text.size() < 32768 && (n = http->read(chunk.data(), Chunk)) > 0)
            text.append((char *)chunk.data(), n);
        auto playlist = stream::parse(text);
        if (!playlist.variant.empty()) {
            if (list != url)
                return; // a master inside a master
            list = stream::join(http->address, playlist.variant);
            continue;
        }
        const std::string base = http->address;
        long long end = playlist.sequence + (long long)playlist.segments.size();
        // Start two to three segments behind the newest, about 6 s for VOV.
        if (next < 0 || next > end + 5)
            next = std::max(playlist.sequence, end - (playlist.target > 5 ? 2 : 3));
        if (next < playlist.sequence)
            next = playlist.sequence;
        bool any = false;
        for (; next < end && !changed(station); ++next) {
            if (!http->get(stream::join(base, playlist.segments[size_t(next - playlist.sequence)]))) {
                ESP_LOGW(TAG, "Segment skipped");
                continue;
            }
            bool first = true, isTs = false;
            int skip = 0;
            ts.restart();
            while ((n = http->read(chunk.data(), Chunk)) > 0) {
                const uint8_t *p = chunk.data();
                if (first) {
                    first = false;
                    isTs = p[0] == 0x47;
                    if (n > 10 && !memcmp(p, "ID3", 3)) // a timestamp before raw AAC
                        skip = 10 + (p[6] << 21 | p[7] << 14 | p[8] << 7 | p[9]);
                }
                int k = std::min(skip, n);
                skip -= k, p += k, n -= k;
                bool ok = true;
                if (isTs)
                    ts.feed(p, n, [&](const uint8_t *q, int m) {
                        ok = ok && decoder->open(ts.mp3()) && decoder->feed(q, m);
                    });
                else if (n)
                    ok = decoder->open(false) && decoder->feed(p, n);
                if (!ok)
                    return;
            }
            if (n < 0)
                http->close(); // cut short: start the next request cleanly
            any = true;
        }
        if (any)
            progress = esp_timer_get_time();
        else if (esp_timer_get_time() - progress > 30 * 1000000LL)
            return; // the list no longer moves
        else
            rest(station, std::clamp(playlist.target * 500, 500, 3000));
    }
}

void run(void *) {
    for (;;) {
        int station = wanted;
        if (station < 0 || held) {
            if (count)
                clear();
            set(Tune::Off);
            vTaskDelay(pdMS_TO_TICKS(50));
            continue;
        }
        clear();
        set(Tune::Connecting);
        const char *url = desk::stations[station].url;
        size_t n = strlen(url);
        if (n > 5 && !strcmp(url + n - 5, ".m3u8"))
            hls(station, url);
        else
            live(station, url);
        if (!changed(station)) {
            ESP_LOGW(TAG, "%s stopped, trying again", desk::stations[station].name);
            set(Tune::Retrying);
            rest(station, 4000);
        }
    }
}
} // namespace

bool play(int station) {
    if (station >= desk::stationCount)
        station = -1;
    if (wanted.exchange(station) == station || station < 0 || worker)
        return true;
    // Decoding needs about 20 KB of stack; in PSRAM it leaves internal
    // memory to Wi-Fi and TLS. This task never writes to flash.
    ring = (int16_t *)heap_caps_malloc(Capacity * 2, MALLOC_CAP_SPIRAM);
    esp_aac_dec_register();
    esp_mp3_dec_register();
    if (!ring || xTaskCreatePinnedToCoreWithCaps(run, "radio", 24576, nullptr, 4, &worker, 1,
                                                 MALLOC_CAP_SPIRAM) != pdPASS) {
        ESP_LOGE(TAG, "Not enough memory");
        heap_caps_free(ring);
        ring = nullptr;
        worker = nullptr;
        wanted = -1;
        set(Tune::NoMemory);
        return false;
    }
    return true;
}
void hold(bool on) {
    held = on;
}
bool pull(int16_t *out, int samples) {
    if (held || wanted < 0)
        return false;
    {
        std::lock_guard<std::mutex> lock(guard);
        if (count < (flowing ? samples : Start)) {
            if (flowing)
                set(Tune::Connecting); // ran dry: buffer again
            flowing = false;
            return false;
        }
        flowing = true;
        for (int i = 0; i < samples; i++, head = (head + 1) % Capacity)
            out[i] = ring[head];
        count -= samples;
    }
    set(Tune::Playing);
    return true;
}
unsigned revision() {
    return rev;
}
void snapshot(desk::RadioView &view) {
    view.station = wanted;
    view.state = state;
}
} // namespace radio
