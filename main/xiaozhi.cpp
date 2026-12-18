#include "xiaozhi.h"
#include "network.h"
#include "cJSON.h"
#include "esp_app_desc.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_audio_enc.h"
#include "esp_audio_types.h"
#include "esp_opus_dec.h"
#include "esp_opus_enc.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "esp_websocket_client.h"
#include "freertos/FreeRTOS.h"
#include "freertos/ringbuf.h"
#include "freertos/task.h"
#include "nvs.h"
#include <algorithm>
#include <atomic>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace xz {
namespace {
constexpr const char *TAG = "xiaozhi";
constexpr const char *OtaUrl = "https://api.tenclass.net/xiaozhi/ota/";
constexpr int Rate = 16000, FrameMs = 60, FrameSamples = Rate / 1000 * FrameMs;
constexpr uint8_t TextItem = 1, AudioItem = 2;

std::mutex guard;      // the fields below
std::mutex checking;   // one OTA request at a time
std::atomic<desk::Assistant> current{desk::Assistant::Off};
std::atomic_bool wanted{};
std::atomic_uint rev{};
std::string wsUrl, wsToken;
desk::Talk shown{};
std::atomic<int64_t> checkedAt{-1}, triedAt{-1};
char mac[18], uuid[37];

int64_t nowMs() {
    return esp_timer_get_time() / 1000;
}
void setStatus(desk::Assistant s) {
    if (current.exchange(s) != s)
        ++rev;
}
// Keeps text the packed font can draw: drops emoji (4-byte UTF-8), the
// variation selector and zero-width joiner that come with them.
void clean(const char *in, char *out, size_t cap) {
    size_t n = 0;
    for (auto p = reinterpret_cast<const unsigned char *>(in); *p && n + 4 < cap;) {
        int len = *p < 0x80 ? 1 : *p >= 0xf0 ? 4 : *p >= 0xe0 ? 3 : 2;
        bool skip = len == 4 || (len == 3 && ((p[0] == 0xef && p[1] == 0xb8 && p[2] == 0x8f) ||
                                              (p[0] == 0xe2 && p[1] == 0x80 && p[2] == 0x8d)));
        for (int i = 0; i < len && *p; ++i, ++p)
            if (!skip)
                out[n++] = char(*p);
    }
    out[n] = 0;
}
void setText(char *field, size_t cap, const char *text) {
    std::lock_guard<std::mutex> lock(guard);
    clean(text, field, cap);
    ++rev;
}

void identity() {
    uint8_t m[6]{};
    esp_read_mac(m, ESP_MAC_WIFI_STA);
    snprintf(mac, sizeof mac, "%02x:%02x:%02x:%02x:%02x:%02x", m[0], m[1], m[2], m[3], m[4], m[5]);
    nvs_handle_t h;
    bool open = nvs_open("desk", NVS_READWRITE, &h) == ESP_OK;
    size_t n = sizeof uuid;
    if (open && nvs_get_str(h, "xz_uuid", uuid, &n) == ESP_OK && strlen(uuid) == 36) {
        nvs_close(h);
        return;
    }
    uint8_t r[16];
    esp_fill_random(r, sizeof r);
    r[6] = (r[6] & 0x0f) | 0x40;
    r[8] = (r[8] & 0x3f) | 0x80;
    snprintf(uuid, sizeof uuid,
             "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x", r[0], r[1],
             r[2], r[3], r[4], r[5], r[6], r[7], r[8], r[9], r[10], r[11], r[12], r[13], r[14], r[15]);
    if (open) {
        if (nvs_set_str(h, "xz_uuid", uuid) == ESP_OK)
            nvs_commit(h);
        nvs_close(h);
    }
}

// Asks the OTA server who we are. A device bound on xiaozhi.me gets the
// WebSocket address and token; a new one gets a six-digit activation code.
bool check() {
    triedAt = nowMs();
    auto app = esp_app_get_description();
    char body[420], agent[48];
    snprintf(body, sizeof body,
             "{\"version\":2,\"language\":\"vi-VN\",\"flash_size\":16777216,\"mac_address\":\"%s\","
             "\"uuid\":\"%s\",\"chip_model_name\":\"esp32s3\",\"application\":{\"name\":\"%s\","
             "\"version\":\"%s\",\"idf_version\":\"%s\"},\"board\":{\"type\":\"fnk0104n\","
             "\"name\":\"fnk0104n\"}}",
             mac, uuid, app->project_name, app->version, app->idf_ver);
    snprintf(agent, sizeof agent, "fw_ESP32_S3/%s", app->version);
    esp_http_client_config_t h{};
    h.url = OtaUrl;
    h.method = HTTP_METHOD_POST;
    h.timeout_ms = 15000;
    h.crt_bundle_attach = esp_crt_bundle_attach;
    h.disable_auto_redirect = true;
    auto client = esp_http_client_init(&h);
    if (!client)
        return false;
    esp_http_client_set_header(client, "Activation-Version", "1");
    esp_http_client_set_header(client, "Device-Id", mac);
    esp_http_client_set_header(client, "Client-Id", uuid);
    esp_http_client_set_header(client, "User-Agent", agent);
    esp_http_client_set_header(client, "Accept-Language", "vi-VN");
    esp_http_client_set_header(client, "Content-Type", "application/json");
    std::string reply;
    int length = strlen(body), status = 0;
    if (esp_http_client_open(client, length) == ESP_OK &&
        esp_http_client_write(client, body, length) == length &&
        esp_http_client_fetch_headers(client) >= 0) {
        status = esp_http_client_get_status_code(client);
        char buffer[512];
        int n;
        while (status == 200 && reply.size() < 16384 &&
               (n = esp_http_client_read(client, buffer, sizeof buffer)) > 0)
            reply.append(buffer, n);
    }
    esp_http_client_cleanup(client);
    if (status != 200) {
        ESP_LOGW(TAG, "OTA check failed, HTTP %d", status);
        return false;
    }
    cJSON *root = cJSON_Parse(reply.c_str());
    if (!root)
        return false;
    std::string code, url, token;
    auto text = [](cJSON *parent, const char *name) -> const char * {
        auto item = cJSON_GetObjectItem(parent, name);
        return cJSON_IsString(item) ? item->valuestring : nullptr;
    };
    auto activation = cJSON_GetObjectItem(root, "activation");
    if (cJSON_IsObject(activation) && text(activation, "code"))
        code = text(activation, "code");
    auto ws = cJSON_GetObjectItem(root, "websocket");
    if (cJSON_IsObject(ws) && text(ws, "url") && text(ws, "token")) {
        url = text(ws, "url");
        token = text(ws, "token");
    }
    cJSON_Delete(root);
    {
        std::lock_guard<std::mutex> lock(guard);
        snprintf(shown.code, sizeof shown.code, "%s", code.c_str());
        wsUrl = url;
        wsToken = token;
        checkedAt = nowMs();
        ++rev;
    }
    bool ready = code.empty() && url.rfind("wss://", 0) == 0;
    setStatus(!code.empty() ? desk::Assistant::NeedCode
              : ready       ? desk::Assistant::Ready
                            : desk::Assistant::Failed);
    ESP_LOGI(TAG, "%s", !code.empty() ? "Waiting for activation on xiaozhi.me"
                        : ready       ? "Activated"
                                      : "No WebSocket in OTA reply");
    return ready;
}

void worker(void *) {
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(1000));
        if (!wanted) {
            setStatus(desk::Assistant::Off);
            continue;
        }
        if (!net::connected())
            continue;
        auto s = current.load();
        int64_t since = nowMs() - triedAt;
        bool due = s == desk::Assistant::Off || triedAt < 0 ||
                   (s == desk::Assistant::NeedCode && since > 10000) ||
                   (s == desk::Assistant::Failed && since > 30000) ||
                   (s == desk::Assistant::Ready && since > 3600000);
        if (!due || !checking.try_lock())
            continue;
        if (s == desk::Assistant::Off)
            setStatus(desk::Assistant::Checking);
        check();
        checking.unlock();
    }
}

// WebSocket events arrive on the client's task; whole messages are queued
// with a one-byte kind prefix for the talking task.
struct Link {
    RingbufHandle_t queue{};
    std::string partial;
    uint8_t kind{};
    std::atomic_bool open{}, closed{};
};
void onEvent(void *arg, esp_event_base_t, int32_t id, void *data) {
    auto &link = *static_cast<Link *>(arg);
    auto e = static_cast<esp_websocket_event_data_t *>(data);
    if (id == WEBSOCKET_EVENT_CONNECTED)
        link.open = true;
    else if (id == WEBSOCKET_EVENT_DISCONNECTED || id == WEBSOCKET_EVENT_CLOSED ||
             id == WEBSOCKET_EVENT_ERROR)
        link.closed = true;
    else if (id == WEBSOCKET_EVENT_DATA && (e->op_code == 1 || e->op_code == 2) && e->data_len >= 0) {
        if (e->payload_offset == 0) {
            link.partial.assign(1, char(e->op_code == 1 ? TextItem : AudioItem));
            link.partial.reserve(e->payload_len + 1);
        }
        link.partial.append(e->data_ptr, e->data_len);
        if (e->payload_offset + e->data_len >= e->payload_len && link.partial.size() > 1) {
            if (xRingbufferSend(link.queue, link.partial.data(), link.partial.size(),
                                pdMS_TO_TICKS(200)) != pdTRUE)
                ESP_LOGW(TAG, "Receive queue full, message dropped");
            link.partial.clear();
        }
    }
}

std::string message(const char *session, const char *type, const char *extra) {
    std::string m = "{\"session_id\":\"";
    m += session;
    m += "\",\"type\":\"";
    m += type;
    m += "\"";
    m += extra;
    m += "}";
    return m;
}

// The server announces itself as an MCP client. This device offers no tools.
void answerMcp(esp_websocket_client_handle_t ws, const char *session, cJSON *payload) {
    auto id = cJSON_GetObjectItem(payload, "id");
    auto method = cJSON_GetObjectItem(payload, "method");
    if (!id || !cJSON_IsString(method))
        return;
    auto app = esp_app_get_description();
    cJSON *reply = cJSON_CreateObject();
    cJSON_AddStringToObject(reply, "session_id", session);
    cJSON_AddStringToObject(reply, "type", "mcp");
    cJSON *body = cJSON_AddObjectToObject(reply, "payload");
    cJSON_AddStringToObject(body, "jsonrpc", "2.0");
    cJSON_AddItemToObject(body, "id", cJSON_Duplicate(id, true));
    if (!strcmp(method->valuestring, "initialize")) {
        cJSON *result = cJSON_AddObjectToObject(body, "result");
        cJSON_AddStringToObject(result, "protocolVersion", "2024-11-05");
        cJSON_AddObjectToObject(cJSON_AddObjectToObject(result, "capabilities"), "tools");
        cJSON *info = cJSON_AddObjectToObject(result, "serverInfo");
        cJSON_AddStringToObject(info, "name", app->project_name);
        cJSON_AddStringToObject(info, "version", app->version);
    } else if (!strcmp(method->valuestring, "tools/list")) {
        cJSON_AddArrayToObject(cJSON_AddObjectToObject(body, "result"), "tools");
    } else {
        cJSON *error = cJSON_AddObjectToObject(body, "error");
        cJSON_AddNumberToObject(error, "code", -32601);
        cJSON_AddStringToObject(error, "message", "Method not found");
    }
    if (char *text = cJSON_PrintUnformatted(reply)) {
        esp_websocket_client_send_text(ws, text, strlen(text), pdMS_TO_TICKS(3000));
        cJSON_free(text);
    }
    cJSON_Delete(reply);
}

struct Opus {
    void *enc{}, *dec{};
    int inBytes{}, outBytes{};
    bool open() {
        esp_opus_enc_config_t e = {
            .sample_rate = ESP_AUDIO_SAMPLE_RATE_16K,
            .channel = ESP_AUDIO_MONO,
            .bits_per_sample = ESP_AUDIO_BIT16,
            .bitrate = ESP_OPUS_BITRATE_AUTO,
            .frame_duration = ESP_OPUS_ENC_FRAME_DURATION_60_MS,
            .application_mode = ESP_OPUS_ENC_APPLICATION_AUDIO,
            .complexity = 0,
            .enable_fec = false,
            .enable_dtx = true,
            .enable_vbr = true,
        };
        // Answers come at 24 kHz; Opus decodes straight to the codec's 16 kHz.
        esp_opus_dec_cfg_t d = {
            .sample_rate = Rate,
            .channel = ESP_AUDIO_MONO,
            .frame_duration = (esp_opus_dec_frame_duration_t)ESP_OPUS_ENC_FRAME_DURATION_60_MS,
            .self_delimited = false,
        };
        if (esp_opus_enc_open(&e, sizeof e, &enc) != ESP_AUDIO_ERR_OK || !enc ||
            esp_opus_dec_open(&d, sizeof d, &dec) != ESP_AUDIO_ERR_OK || !dec)
            return false;
        esp_opus_enc_get_frame_size(enc, &inBytes, &outBytes);
        return inBytes == FrameSamples * 2 && outBytes > 0;
    }
    ~Opus() {
        if (enc)
            esp_opus_enc_close(enc);
        if (dec)
            esp_opus_dec_close(dec);
    }
};
} // namespace

void start() {
    identity();
    if (xTaskCreate(worker, "xiaozhi", 6144, nullptr, 2, nullptr) != pdPASS)
        ESP_LOGE(TAG, "Cannot start activation task");
}
void enable(bool on) {
    wanted = on;
}
desk::Assistant status() {
    return current.load();
}
unsigned revision() {
    return rev.load();
}
void snapshot(desk::Talk &talk) {
    std::lock_guard<std::mutex> lock(guard);
    talk = shown;
    talk.status = current.load();
}

Result talk(const int16_t *pcm, int samples, const std::function<bool(const int16_t *, int)> &sink,
            const std::function<bool()> &cancelled) {
    setText(shown.heard, sizeof shown.heard, "");
    setText(shown.reply, sizeof shown.reply, "");
    if (current != desk::Assistant::Ready || nowMs() - checkedAt.load() > 600000) {
        std::lock_guard<std::mutex> lock(checking);
        if (!check())
            return current == desk::Assistant::NeedCode ? Result::NeedCode : Result::Failed;
    }
    std::string url, headers;
    {
        std::lock_guard<std::mutex> lock(guard);
        url = wsUrl;
        headers = "Authorization: Bearer " + wsToken + "\r\nProtocol-Version: 1\r\nDevice-Id: " +
                  mac + "\r\nClient-Id: " + uuid + "\r\n";
    }
    Opus opus;
    if (!opus.open()) {
        ESP_LOGE(TAG, "Opus codec unavailable");
        return Result::Failed;
    }
    Link link;
    link.queue = xRingbufferCreateWithCaps(64 * 1024, RINGBUF_TYPE_NOSPLIT, MALLOC_CAP_SPIRAM);
    if (!link.queue)
        return Result::Failed;
    esp_websocket_client_config_t w{};
    w.uri = url.c_str();
    w.headers = headers.c_str();
    w.crt_bundle_attach = esp_crt_bundle_attach;
    w.buffer_size = 4096;
    w.task_stack = 6144;
    w.network_timeout_ms = 10000;
    w.disable_auto_reconnect = true;
    auto ws = esp_websocket_client_init(&w);
    Result result = Result::Failed;
    std::vector<uint8_t> packet(opus.outBytes);
    std::vector<int16_t> frame(FrameSamples), decoded(FrameSamples * 2);
    std::string session;
    bool hello = false, sent = false, finished = false;
    int64_t started = nowMs(), last = started;
    if (!ws || esp_websocket_register_events(ws, WEBSOCKET_EVENT_ANY, onEvent, &link) != ESP_OK ||
        esp_websocket_client_start(ws) != ESP_OK)
        goto done;
    while (!link.open && !link.closed && nowMs() - started < 10000 && !cancelled())
        vTaskDelay(pdMS_TO_TICKS(20));
    if (!link.open) {
        ESP_LOGW(TAG, "WebSocket did not open");
        goto done;
    }
    {
        static const char helloText[] =
            "{\"type\":\"hello\",\"version\":1,\"features\":{\"mcp\":true},\"transport\":\"websocket\","
            "\"audio_params\":{\"format\":\"opus\",\"sample_rate\":16000,\"channels\":1,"
            "\"frame_duration\":60}}";
        if (esp_websocket_client_send_text(ws, helloText, sizeof helloText - 1, pdMS_TO_TICKS(5000)) < 0)
            goto done;
    }
    last = nowMs();
    while (!finished && !cancelled()) {
        size_t size = 0;
        auto item = static_cast<uint8_t *>(xRingbufferReceive(link.queue, &size, pdMS_TO_TICKS(100)));
        if (!item) {
            int64_t quiet = nowMs() - last;
            if (link.closed || (!hello && quiet > 10000) || quiet > 20000 || nowMs() - started > 120000)
                break;
            continue;
        }
        last = nowMs();
        if (item[0] == AudioItem && sent) {
            esp_audio_dec_in_raw_t in = {
                .buffer = item + 1,
                .len = uint32_t(size - 1),
                .consumed = 0,
                .frame_recover = ESP_AUDIO_DEC_RECOVERY_NONE,
            };
            esp_audio_dec_out_frame_t out = {
                .buffer = reinterpret_cast<uint8_t *>(decoded.data()),
                .len = uint32_t(decoded.size() * 2),
                .decoded_size = 0,
            };
            esp_audio_dec_info_t info{};
            if (esp_opus_dec_decode(opus.dec, &in, &out, &info) == ESP_AUDIO_ERR_OK &&
                out.decoded_size && !sink(decoded.data(), out.decoded_size / 2))
                finished = true;
        } else if (item[0] == TextItem) {
            std::string text(reinterpret_cast<char *>(item + 1), size - 1);
            cJSON *root = cJSON_Parse(text.c_str());
            auto field = [&](const char *name) -> const char * {
                auto v = cJSON_GetObjectItem(root, name);
                return cJSON_IsString(v) ? v->valuestring : "";
            };
            std::string type = root ? field("type") : "";
            if (type == "hello" && !hello) {
                hello = true;
                session = field("session_id");
                std::string start = message(session.c_str(), "listen",
                                            ",\"state\":\"start\",\"mode\":\"manual\"");
                bool ok = esp_websocket_client_send_text(ws, start.data(), start.size(),
                                                         pdMS_TO_TICKS(5000)) >= 0;
                // Send everything recorded, one 60 ms Opus frame at a time.
                for (int pos = 0; ok && pos < samples && !cancelled(); pos += FrameSamples) {
                    int n = std::min(FrameSamples, samples - pos);
                    memcpy(frame.data(), pcm + pos, n * 2);
                    std::fill(frame.begin() + n, frame.end(), 0);
                    esp_audio_enc_in_frame_t in = {
                        .buffer = reinterpret_cast<uint8_t *>(frame.data()),
                        .len = uint32_t(FrameSamples * 2),
                    };
                    esp_audio_enc_out_frame_t out = {
                        .buffer = packet.data(),
                        .len = uint32_t(packet.size()),
                        .encoded_bytes = 0,
                    };
                    if (esp_opus_enc_process(opus.enc, &in, &out) != ESP_AUDIO_ERR_OK)
                        ok = false;
                    else if (out.encoded_bytes &&
                             esp_websocket_client_send_bin(ws, reinterpret_cast<char *>(packet.data()),
                                                           out.encoded_bytes, pdMS_TO_TICKS(5000)) < 0)
                        ok = false;
                }
                std::string stop = message(session.c_str(), "listen", ",\"state\":\"stop\"");
                if (ok && esp_websocket_client_send_text(ws, stop.data(), stop.size(),
                                                         pdMS_TO_TICKS(5000)) >= 0) {
                    sent = true;
                    result = Result::Ok;
                } else
                    finished = true;
                last = nowMs();
            } else if (type == "mcp") {
                auto payload = cJSON_GetObjectItem(root, "payload");
                if (cJSON_IsObject(payload))
                    answerMcp(ws, session.c_str(), payload);
            } else if (type == "stt") {
                setText(shown.heard, sizeof shown.heard, field("text"));
            } else if (type == "tts") {
                std::string state = field("state");
                if (state == "sentence_start")
                    setText(shown.reply, sizeof shown.reply, field("text"));
                if (state == "stop")
                    finished = true;
            } else if (type == "alert") {
                setText(shown.reply, sizeof shown.reply, field("message"));
                finished = true;
                result = Result::Failed;
            }
            cJSON_Delete(root);
        }
        vRingbufferReturnItem(link.queue, item);
    }
    if (cancelled() && hello) {
        std::string abort = message(session.c_str(), "abort", "");
        esp_websocket_client_send_text(ws, abort.data(), abort.size(), pdMS_TO_TICKS(1000));
    }
done:
    if (ws) {
        if (link.open && !link.closed)
            esp_websocket_client_close(ws, pdMS_TO_TICKS(2000));
        esp_websocket_client_destroy(ws);
    }
    vRingbufferDeleteWithCaps(link.queue);
    ESP_LOGI(TAG, "Session %s after %lld ms", result == Result::Ok ? "done" : "failed",
             (long long)(nowMs() - started));
    return result;
}
} // namespace xz
