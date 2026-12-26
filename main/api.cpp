#include "api.h"
#include "network.h"
#include "decoder.h"
#include "cJSON.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_http_server.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/task.h"
#include "nvs.h"
#include <atomic>
#include <cstdlib>
#include <ctime>
#include <memory>
#include <mutex>
#include <new>

namespace api {
namespace {
constexpr const char *TAG = "api";
struct Record {
    uint32_t version = 1;
    ai::Config config{};
};
std::mutex guard;   // the fields below
std::mutex request; // one question or probe at a time
Record saved{};
bool searching = false; // saved apart, so older firmware still reads the record
ai::Memory memory;
unsigned chapter = 0; // changes when the conversation is dropped
desk::Talk shown{};
desk::ApiView view{};
std::atomic_uint rev{};
httpd_handle_t server;
int wrong = 0; // codes refused since the last new one

using Sink = std::function<bool(const char *, int)>;
using Stop = std::function<bool()>;
struct Part {
    const char *data;
    size_t size;
};
struct Reply {
    int status = 0; // 0 when the service did not answer
    std::string text;
};
void setText(char *field, size_t cap, const std::string &text) {
    std::lock_guard<std::mutex> lock(guard);
    ai::clean(text.c_str(), field, cap);
    ++rev;
}
void setNote(const std::string &text, bool good, bool busy = false) {
    std::lock_guard<std::mutex> lock(guard);
    ai::clean(text.c_str(), view.note, sizeof view.note);
    view.good = good, view.busy = busy;
    ++rev;
}
ai::Config config() {
    std::lock_guard<std::mutex> lock(guard);
    return saved.config;
}
bool searchOn() {
    std::lock_guard<std::mutex> lock(guard);
    return searching;
}
bool store(const Record &r) {
    nvs_handle_t h;
    if (nvs_open("desk", NVS_READWRITE, &h) != ESP_OK)
        return false;
    bool ok = nvs_set_blob(h, "api", &r, sizeof r) == ESP_OK && nvs_commit(h) == ESP_OK;
    nvs_close(h);
    return ok;
}
// Saves first, then uses. What was said does not follow to another service.
bool apply(const ai::Config &next) {
    std::lock_guard<std::mutex> lock(guard);
    Record r{};
    r.config = next;
    if (!store(r)) {
        ESP_LOGE(TAG, "Settings not saved");
        return false;
    }
    if (strcmp(saved.config.url, next.url)) {
        memory.clear();
        ++chapter;
        shown = {};
    }
    saved = r;
    view.note[0] = 0;
    ++rev;
    return true;
}

bool keepSearch(bool on) {
    std::lock_guard<std::mutex> lock(guard);
    if (on == searching)
        return true;
    nvs_handle_t h;
    if (nvs_open("desk", NVS_READWRITE, &h) != ESP_OK)
        return false;
    const bool ok = nvs_set_u8(h, "apiweb", on) == ESP_OK && nvs_commit(h) == ESP_OK;
    nvs_close(h);
    if (ok) {
        searching = on;
        view.note[0] = 0;
        ++rev;
    }
    return ok;
}

// A 200 answer goes to `sink` when there is one, anything else to `text`.
Reply post(const std::string &url, const char *key, const char *type, std::initializer_list<Part> body,
           const Sink &sink, const Stop &stop, int timeout = 45000) {
    Reply reply;
    esp_http_client_config_t h{};
    h.url = url.c_str();
    h.method = HTTP_METHOD_POST;
    h.timeout_ms = timeout;
    h.crt_bundle_attach = esp_crt_bundle_attach;
    h.disable_auto_redirect = true; // the key stays with the address typed
    h.buffer_size = 2048;
    h.buffer_size_tx = 2048; // room for a long key
    auto client = esp_http_client_init(&h);
    if (!client)
        return reply;
    int total = 0;
    for (const auto &p : body)
        total += int(p.size);
    const std::string bearer = std::string("Bearer ") + key;
    bool ok = esp_http_client_set_header(client, "Content-Type", type) == ESP_OK &&
              (!*key || esp_http_client_set_header(client, "Authorization", bearer.c_str()) == ESP_OK) &&
              esp_http_client_open(client, total) == ESP_OK;
    for (const auto &p : body)
        for (size_t at = 0; ok && at < p.size;) {
            int n = esp_http_client_write(client, p.data + at, int(std::min<size_t>(4096, p.size - at)));
            ok = n > 0 && !stop();
            at += ok ? n : 0;
        }
    if (ok && esp_http_client_fetch_headers(client) >= 0) {
        reply.status = esp_http_client_get_status_code(client);
        const bool forward = sink && reply.status == 200;
        char buffer[1024];
        int n = 0;
        while (!stop() && (n = esp_http_client_read(client, buffer, sizeof buffer)) > 0) {
            if (forward) {
                if (!sink(buffer, n))
                    break;
            } else if (reply.text.size() + n > 65536)
                break;
            else
                reply.text.append(buffer, n);
        }
        if (n < 0 && !forward)
            reply.status = 0;
    }
    esp_http_client_cleanup(client);
    return reply;
}
std::string field(const std::string &json, std::initializer_list<const char *> path) {
    cJSON *root = cJSON_Parse(json.c_str()), *at = root;
    for (auto name : path)
        at = cJSON_IsArray(at) ? cJSON_GetArrayItem(at, atoi(name)) : cJSON_GetObjectItemCaseSensitive(at, name);
    std::string out = cJSON_IsString(at) ? at->valuestring : "";
    cJSON_Delete(root);
    return out;
}
std::string reason(const Reply &r) {
    switch (r.status) {
    case 0: return "Không kết nối được máy chủ API";
    case 200: return "Trả lời không đúng dạng OpenAI";
    case 401: case 403: return "Key bị từ chối (" + std::to_string(r.status) + ")";
    case 429: return "Hết hạn mức hoặc gọi quá nhanh (429)";
    default: break;
    }
    auto why = field(r.text, {"error", "message"});
    return (r.status == 404 ? "Sai URL hoặc model (404)" : "API báo lỗi " + std::to_string(r.status)) +
           (why.empty() ? "" : ": " + ai::clip(ai::plain(why), 120));
}
std::string rules(bool search) {
    std::string text = "Bạn là trợ lý giọng nói tiếng Việt trên một chiếc đồng hồ để bàn. Trả lời tối đa 3 câu "
                       "ngắn, tự nhiên để đọc qua loa. Không dùng Markdown, danh sách hay biểu tượng cảm xúc.";
    if (net::clockSet()) {
        static const char *days[] = {"Chủ nhật", "Thứ hai", "Thứ ba", "Thứ tư", "Thứ năm", "Thứ sáu", "Thứ bảy"};
        time_t now = time(nullptr);
        tm t{};
        localtime_r(&now, &t);
        char line[96];
        strftime(line, sizeof line, " %H:%M ngày %d/%m/%Y.", &t);
        text += std::string(" Bây giờ là ") + days[t.tm_wday] + line;
    }
    if (search)
        text += " Khi câu hỏi cần thông tin mới hoặc bạn không chắc, hãy tìm trên web rồi mới trả lời. Không đọc "
                "đường link và không chèn nguồn trích dẫn.";
    return text;
}
Reply chat(const ai::Config &c, const std::string &body, const Stop &stop, bool search) {
    return post(std::string(c.url) + "/chat/completions", c.key, "application/json", {{body.data(), body.size()}},
                nullptr, stop, search ? 90000 : 45000);
}
// Speech may live at another service with its own key.
std::string speechUrl(const ai::Config &c, const char *path) {
    return std::string(c.voiceUrl[0] ? c.voiceUrl : c.url) + path;
}
const char *speechKey(const ai::Config &c) {
    return c.voiceUrl[0] ? c.voiceKey : c.key;
}
Reply hear(const ai::Config &c, const int16_t *pcm, int samples, const Stop &stop) {
    ai::Form form(c.stt, uint32_t(samples * 2));
    return post(speechUrl(c, "/audio/transcriptions"), speechKey(c), ai::Form::type,
                {{form.head.data(), form.head.size()},
                 {reinterpret_cast<const char *>(pcm), size_t(samples) * 2},
                 {form.tail.data(), form.tail.size()}},
                nullptr, stop);
}
// Reads one part aloud. Empty when the sound was good, or the reason; `split`
// tells that the service wants less text at once, and then nothing was heard.
std::string say(const ai::Config &c, const std::string &text,
                const std::function<bool(const int16_t *, int)> &sink, const Stop &stop, bool &split) {
    std::unique_ptr<stream::Resampler> convert(new (std::nothrow) stream::Resampler);
    if (!convert)
        return "Không đủ bộ nhớ";
    ai::Sound sound;
    ai::Wav wav;
    std::unique_ptr<Decoder> mp3;
    int16_t out[320];
    int n = 0;
    bool more = true;
    auto fromWav = [&](const char *p, int size) {
        return wav.feed(p, size, [&](const int16_t *frame, int frames) {
            if (convert->inputRate() != wav.rate)
                convert->set(wav.rate, wav.channels);
            convert->feed(frame, frames, [&](int16_t v) {
                out[n++] = v;
                if (n == 320) {
                    more = more && sink(out, n);
                    n = 0;
                }
            });
        }) && more;
    };
    auto fromMp3 = [&](const char *p, int size) {
        if (!mp3) {
            mp3 = std::make_unique<Decoder>(sink);
            if (!mp3->open(true))
                return false;
        }
        return mp3->feed(reinterpret_cast<const uint8_t *>(p), size);
    };
    // WAV is asked for, but some services send MP3 all the same.
    std::string body = "{\"model\":" + ai::quote(c.tts) + ",\"voice\":" + ai::quote(c.voice) +
                       ",\"input\":" + ai::quote(text) + ",\"response_format\":\"wav\"}";
    auto reply = post(speechUrl(c, "/audio/speech"), speechKey(c), "application/json", {{body.data(), body.size()}},
                      [&](const char *p, int size) { return sound.feed(p, size, fromWav, fromMp3); }, stop);
    if (n && more)
        sink(out, n);
    if (mp3)
        mp3->finish();
    split = ai::tooLong(reply.status, reply.text);
    if (reply.status != 200)
        return reason(reply);
    return wav.sound || (mp3 && mp3->sound) ? "" : "Dịch vụ đọc không trả về WAV hoặc MP3";
}
// The whole answer, in as many parts as the service needs.
std::string speak(const ai::Config &c, const std::string &text,
                  const std::function<bool(const int16_t *, int)> &sink, const Stop &stop) {
    std::string left = ai::spoken(text);
    size_t most = ai::portion(c.tts);
    bool more = true;
    auto pass = [&](const int16_t *pcm, int n) { return more = more && sink(pcm, n); };
    while (!left.empty() && more && !stop()) {
        const std::string before = left, part = ai::piece(left, most);
        if (part.empty())
            break;
        bool split = false;
        const std::string why = say(c, part, pass, stop, split);
        if (split && part.size() > ai::shortest) {
            most = std::max(ai::shortest, part.size() / 2);
            left = before;
        } else if (!why.empty())
            return why;
    }
    return "";
}

void probeTask(void *) {
    {
        std::lock_guard<std::mutex> one(request);
        const auto c = config();
        const Stop never = [] { return false; };
        const bool search = searchOn();
        auto r = chat(c, ai::Memory{}.request(c.chat, "Trả lời một từ.", "Chào", search), never, search);
        std::string why;
        if (r.status != 200 || field(r.text, {"choices", "0", "message", "content"}).empty())
            why = reason(r);
        if (!why.empty())
            setNote((search && r.status == 400 ? "Trò chuyện (thử tắt Tìm web): " : "Trò chuyện: ") + why, false);
        else {
            setNote("Trò chuyện được • Đang thử giọng nói...", true, true);
            std::string silent, mute;
            const int samples = 16000;
            std::unique_ptr<int16_t[]> quiet(new (std::nothrow) int16_t[samples]());
            if (quiet)
                if (auto h = hear(c, quiet.get(), samples, never); h.status != 200)
                    mute = reason(h);
            silent = speak(c, "Xin chào", [](const int16_t *, int) { return true; }, never);
            if (mute.empty() && silent.empty())
                setNote("Trò chuyện, nghe và đọc đều chạy", true);
            else
                setNote(!mute.empty() ? "Trò chuyện được • Nghe: " + mute : "Trò chuyện, nghe được • Đọc: " + silent,
                        false);
        }
    }
    vTaskDeleteWithCaps(nullptr);
}

void newCode() { // with `guard` held
    snprintf(view.code, sizeof view.code, "%06u", unsigned(esp_random() % 1000000));
    wrong = 0;
    ++rev;
}
constexpr const char *names[ai::fields] = {"url", "key", "chat", "voice", "voiceUrl", "voiceKey", "stt", "tts"};
esp_err_t page(httpd_req_t *r) {
    static const char html[] =
        "<!doctype html><meta charset=utf-8><meta name=viewport content='width=device-width'>"
        "<title>Trợ lý AI</title><style>body{font:17px sans-serif;max-width:30em;margin:1.5em auto;padding:0 1em}"
        "label{display:block;margin:.9em 0 .2em}input{width:100%;box-sizing:border-box;font:inherit;padding:.5em}"
        "input[type=checkbox]{width:auto}button{font:inherit;padding:.6em 1.4em;margin-top:1.2em}small{color:#666}</style>"
        "<h2>API AI kiểu OpenAI</h2><form id=f>"
        "<label>URL API</label><input name=url placeholder='https://api.openai.com/v1' autocapitalize=off>"
        "<label>Key</label><input name=key autocomplete=off autocapitalize=off>"
        "<label>Model trò chuyện</label><input name=chat autocapitalize=off>"
        "<label><input type=checkbox name=web> Tìm web khi cần (9router với model cx/...)</label>"
        "<h3>Giọng nói</h3><small>Để trống URL và key nếu dùng chung nhà cung cấp ở trên.</small>"
        "<label>URL giọng nói</label><input name=voiceUrl autocapitalize=off>"
        "<label>Key giọng nói</label><input name=voiceKey autocomplete=off autocapitalize=off>"
        "<label>Model nhận giọng nói</label><input name=stt autocapitalize=off>"
        "<label>Model đọc (chọn hoặc gõ)</label><input name=tts list=voices autocapitalize=off>"
        "<label>Tên giọng</label><input name=voice autocapitalize=off>"
        "<h3>Mã trên màn hình mạch</h3><input name=code inputmode=numeric maxlength=6 required>"
        "<button>Lưu vào mạch</button></form><p id=m></p>"
        "<small>Trang này gửi key qua Wi-Fi không mã hóa. Chỉ dùng trên mạng của bạn.</small><script>"
        "fetch('/config').then(r=>r.json()).then(c=>{for(const k in c)if(k=='key'||k=='voiceKey')"
        "f[k].placeholder=c[k]?'Đã lưu, để trống để giữ':'Chưa có';else if(k=='web')f.web.checked=c.web;else f[k].value=c[k]});"
        "f.onsubmit=e=>{e.preventDefault();m.textContent='Đang lưu...';"
        "fetch('/config',{method:'POST',headers:{'Content-Type':'application/json'},"
        "body:JSON.stringify(Object.fromEntries(new FormData(f)))}).then(r=>r.text())"
        ".then(t=>m.textContent=t).catch(()=>m.textContent='Mất kết nối với mạch')}</script>";
    httpd_resp_set_type(r, "text/html; charset=utf-8");
    std::string list = "<datalist id=voices>";
    for (const auto &p : ai::presets)
        list += std::string("<option value='") + p.model + "'>" + p.name + " (" + p.about + ")</option>";
    list += "</datalist>";
    if (httpd_resp_send_chunk(r, html, sizeof html - 1) != ESP_OK ||
        httpd_resp_send_chunk(r, list.data(), list.size()) != ESP_OK)
        return ESP_FAIL;
    return httpd_resp_send_chunk(r, nullptr, 0);
}
// The keys themselves never leave the board, only whether there is one.
esp_err_t read(httpd_req_t *r) {
    const auto c = config();
    std::string out = "{";
    for (int i = 0; i < ai::fields; i++) {
        out += (i ? ",\"" : "\"") + std::string(names[i]) + "\":";
        out += ai::secret(i) ? (c.text(i)[0] ? "true" : "false") : ai::quote(c.text(i));
    }
    out += std::string(",\"web\":") + (searchOn() ? "true}" : "false}");
    httpd_resp_set_type(r, "application/json");
    httpd_resp_set_hdr(r, "Cache-Control", "no-store");
    return httpd_resp_send(r, out.data(), out.size());
}
esp_err_t write(httpd_req_t *r) {
    httpd_resp_set_type(r, "text/plain; charset=utf-8");
    auto refuse = [r](const char *status, const char *text) {
        httpd_resp_set_status(r, status);
        return httpd_resp_sendstr(r, text);
    };
    // Other web sites cannot send this type here without the browser asking.
    char type[40]{};
    httpd_req_get_hdr_value_str(r, "Content-Type", type, sizeof type);
    if (strncmp(type, "application/json", 16) || !r->content_len || r->content_len > 4096)
        return refuse("400 Bad Request", "Yêu cầu không hợp lệ");
    std::string body(r->content_len, 0);
    for (size_t got = 0; got < body.size();) {
        int n = httpd_req_recv(r, &body[got], body.size() - got);
        if (n <= 0)
            return ESP_FAIL;
        got += n;
    }
    {
        const std::string code = field(body, {"code"});
        std::lock_guard<std::mutex> lock(guard);
        if (code != view.code) {
            if (++wrong >= 5)
                newCode();
            return refuse("403 Forbidden", "Sai mã. Xem mã 6 số đang hiện trên màn hình mạch.");
        }
        wrong = 0;
    }
    auto next = config();
    for (int i = 0; i < ai::fields; i++) {
        const std::string text = field(body, {names[i]});
        if (ai::secret(i) && text.empty())
            continue;
        if (!ai::assign(next, i, text.c_str()))
            return refuse("400 Bad Request", ai::isUrl(i) ? "URL không dùng được. Cần https://, hoặc http:// với "
                                                            "địa chỉ trong mạng nhà như 192.168.1.10."
                                                          : "Có ô chứa ký tự lạ hoặc quá dài.");
    }
    if (!apply(next) || !keepSearch(!field(body, {"web"}).empty())) // a ticked box is sent as "on"
        return refuse("500 Internal Server Error", "Không ghi được vào Flash");
    return httpd_resp_sendstr(r, "Đã lưu. Chạm Thử API trên mạch để kiểm tra.");
}
} // namespace

void start() {
    esp_mp3_dec_register();
    nvs_handle_t h;
    if (nvs_open("desk", NVS_READONLY, &h) != ESP_OK)
        return;
    auto r = std::make_unique<Record>();
    size_t size = sizeof *r;
    if (nvs_get_blob(h, "api", r.get(), &size) == ESP_OK && size == sizeof *r && r->version == 1) {
        for (int i = 0; i < ai::fields; i++)
            r->config.text(i)[ai::room[i]] = 0;
        saved = *r;
    }
    uint8_t on = 0;
    if (nvs_get_u8(h, "apiweb", &on) == ESP_OK)
        searching = on != 0;
    nvs_close(h);
    ++rev;
}
bool ready() {
    std::lock_guard<std::mutex> lock(guard);
    return ai::ready(saved.config);
}
bool set(int i, const char *text) {
    auto next = config();
    return ai::assign(next, i, text) && apply(next);
}
void web(bool on) {
    if (!keepSearch(on))
        setNote("Không ghi được vào Flash", false);
}
void forget() {
    std::lock_guard<std::mutex> lock(guard);
    memory.clear();
    ++chapter;
    shown = {};
    ++rev;
}
void probe() {
    {
        std::lock_guard<std::mutex> lock(guard);
        if (view.busy)
            return;
    }
    if (!ready() || !net::connected() || !net::clockSet()) {
        setNote(!ready() ? "Điền URL và model trước" : !net::connected() ? "Chưa có Wi-Fi" : "Đang chờ lấy giờ", false);
        return;
    }
    setNote("Đang thử API...", true, true);
    // Room for the MP3 decoder; in PSRAM, as this task never writes to flash.
    if (xTaskCreateWithCaps(probeTask, "api-probe", 24576, nullptr, 3, nullptr, MALLOC_CAP_SPIRAM) != pdPASS)
        setNote("Không đủ bộ nhớ", false);
}
void serve(bool on) {
    if (on == (server != nullptr))
        return;
    if (!on) {
        httpd_stop(server);
        server = nullptr;
        std::lock_guard<std::mutex> lock(guard);
        view.address[0] = view.code[0] = 0;
        ++rev;
        return;
    }
    esp_netif_ip_info_t ip{};
    auto netif = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    if (!netif || esp_netif_get_ip_info(netif, &ip) != ESP_OK || !ip.ip.addr)
        return;
    {
        std::lock_guard<std::mutex> lock(guard);
        newCode(); // before the first request can arrive
        snprintf(view.address, sizeof view.address, "http://" IPSTR, IP2STR(&ip.ip));
    }
    httpd_config_t c = HTTPD_DEFAULT_CONFIG();
    c.stack_size = 8192;
    if (httpd_start(&server, &c) != ESP_OK) {
        server = nullptr;
        std::lock_guard<std::mutex> lock(guard);
        view.address[0] = view.code[0] = 0;
        return;
    }
    auto add = [](const char *uri, httpd_method_t method, esp_err_t (*handler)(httpd_req_t *)) {
        httpd_uri_t u{};
        u.uri = uri, u.method = method, u.handler = handler;
        httpd_register_uri_handler(server, &u);
    };
    add("/", HTTP_GET, page);
    add("/config", HTTP_GET, read);
    add("/config", HTTP_POST, write);
}
unsigned revision() {
    return rev;
}
void snapshot(desk::ApiView &out, desk::Talk &talk) {
    std::lock_guard<std::mutex> lock(guard);
    const auto &c = saved.config;
    for (int i = 0; i < ai::fields; i++) {
        const char *t = c.text(i);
        size_t n = strlen(t);
        if (ai::secret(i) && n) // the end is enough to recognise a key
            snprintf(view.value[i], sizeof view.value[i], "••••%s", n > 12 ? t + n - 4 : "");
        else
            snprintf(view.value[i], sizeof view.value[i], "%s", t);
    }
    view.ready = ai::ready(c);
    view.web = searching;
    out = view;
    talk = shown;
    talk.turns = uint8_t(memory.size());
}

bool talk(const int16_t *pcm, int samples, const std::function<bool(const int16_t *, int)> &sink,
          const std::function<bool()> &cancelled) {
    std::lock_guard<std::mutex> one(request);
    setText(shown.heard, sizeof shown.heard, "");
    setText(shown.reply, sizeof shown.reply, "");
    auto fail = [](const std::string &why) {
        setText(shown.reply, sizeof shown.reply, why);
        return false;
    };
    if (!net::clockSet())
        return fail("Chưa có giờ nên chưa kết nối an toàn được. Đợi một lát rồi thử lại.");
    const auto c = config();
    auto r = hear(c, pcm, samples, cancelled);
    if (cancelled())
        return false;
    if (r.status != 200)
        return fail("Nghe: " + reason(r));
    const std::string question = ai::clip(ai::plain(field(r.text, {"text"})), 800);
    if (question.empty())
        return fail("Không nghe rõ. Giữ nút và nói lại nhé.");
    setText(shown.heard, sizeof shown.heard, question);
    std::string body, bare; // `bare` asks again where searching is refused
    unsigned during;
    {
        std::lock_guard<std::mutex> lock(guard);
        during = chapter;
        body = memory.request(c.chat, rules(searching), question, searching);
        if (searching)
            bare = memory.request(c.chat, rules(false), question);
    }
    r = chat(c, body, cancelled, !bare.empty());
    if (!bare.empty() && (r.status == 400 || r.status == 422) && !cancelled()) {
        const std::string why = reason(r);
        r = chat(c, bare, cancelled, false);
        if (r.status == 200)
            setNote("Không tìm web được: " + why, false);
    }
    if (cancelled())
        return false;
    const std::string answer = ai::plain(r.status == 200 ? field(r.text, {"choices", "0", "message", "content"}) : "");
    if (answer.empty())
        return fail(reason(r));
    {
        std::lock_guard<std::mutex> lock(guard);
        if (during == chapter) // not dropped meanwhile
            memory.add(question, answer);
    }
    setText(shown.reply, sizeof shown.reply, answer);
    const std::string why = speak(c, ai::clip(answer, 900), sink, cancelled);
    if (!why.empty() && !cancelled()) {
        ESP_LOGW(TAG, "No speech");
        setNote("Đọc: " + why, false);
        setText(shown.reply, sizeof shown.reply, answer + " (Chưa đọc được: " + why + ")");
    }
    return true;
}
bool sample(const std::function<bool(const int16_t *, int)> &sink, const std::function<bool()> &cancelled) {
    std::lock_guard<std::mutex> one(request);
    const auto c = config();
    const std::string why = !ai::ready(c)       ? "Điền URL và model trước"
                            : !net::clockSet() ? "Đang chờ lấy giờ"
                                               : speak(c, "Xin chào! Mình là trợ lý của bạn, rất vui được gặp bạn.",
                                                       sink, cancelled);
    if (cancelled())
        return false;
    setNote(why.empty() ? "" : "Đọc: " + why, why.empty());
    return why.empty();
}
} // namespace api
