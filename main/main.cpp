#include "api.h"
#include "board.h"
#include "feed.h"
#include "network.h"
#include "ota.h"
#include "radio.h"
#include "shell.h"
#include "storage.h"
#include "xiaozhi.h"
#include "esp_timer.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <atomic>
#include <cstdlib>
#include <cstring>

using namespace desk;
namespace {
constexpr int Rate = 16000, Block = 640, MaxIn = Rate * 2 * 12, MaxOut = Rate * 2 * 45;
std::atomic<Voice> state{Voice::Idle};
std::atomic_bool pressed{}, alarmOn{};
// Set while the assistant still writes the answer; the speaker plays as it grows.
std::atomic_bool streaming{}, useXiaozhi{true};
std::atomic_bool sampling{}; // the recorder is to play a sample, not to listen
std::atomic_uint generation{};
TaskHandle_t recorder;
char *question, *answer;
std::atomic_int answerSize{};
bool sound;
std::atomic_int requestedVolume{55};
int64_t ms() {
    return esp_timer_get_time() / 1000;
}
struct Panel : Host {
    int64_t ms() override { return ::ms(); }
    void show(const uint16_t *frame, int turn, bool all) override { board::show(frame, turn, all); }
    void present(const Motion &motion, int turn) override { board::present(motion, turn); }
} panel;
void pauseMs(int n) {
    vTaskDelay(pdMS_TO_TICKS(n));
}

// Fills the answer buffer from `run(keep, stop)` while the speaker empties it.
template <class Run> void deliver(unsigned id, Run &&run) {
    state = Voice::Waiting;
    answerSize = 0;
    streaming = true;
    auto stop = [id]() { return id != generation || alarmOn; };
    auto keep = [id](const int16_t *pcm, int samples) {
        int have = answerSize, bytes = samples * 2;
        if (id != generation || alarmOn || have + bytes > MaxOut)
            return false;
        memcpy(answer + have, pcm, bytes);
        answerSize = have + bytes;
        // Start once 0.3 s is buffered so a slow packet does not cut a word.
        if (state == Voice::Waiting && have + bytes >= Rate * 2 * 3 / 10)
            state = Voice::Playing;
        return true;
    };
    const auto result = run(keep, stop);
    streaming = false;
    if (state == Voice::Waiting) {
        if (stop())
            state = Voice::Idle;
        else if (answerSize)
            state = Voice::Playing;
        else
            state = result == xz::Result::NeedCode ? Voice::Setup
                    : result == xz::Result::Ok     ? Voice::Idle
                                                   : Voice::Failed;
    }
}
void record(void *) {
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        auto id = generation.load();
        if (sampling.exchange(false)) {
            deliver(id, [](auto &keep, auto &stop) {
                return api::sample(keep, stop) ? xz::Result::Ok : xz::Result::Failed;
            });
            continue;
        }
        int used = 0;
        // Drain more than one RX DMA queue before keeping the first sample.
        bool ok = true;
        for (int i = 0; i < 6 && ok && pressed; ++i)
            ok = board::capture(question, Block);
        while (ok && pressed && used + Block <= MaxIn && id == generation) {
            ok = board::capture(question + used, Block);
            if (ok)
                used += Block;
        }
        const bool cloud = useXiaozhi, own = !cloud && api::ready();
        if (ok && used >= Rate * 2 / 4 && id == generation && !alarmOn && (cloud || own)) {
            deliver(id, [&](auto &keep, auto &stop) {
                auto pcm = reinterpret_cast<int16_t *>(question);
                auto result = cloud                                 ? xz::talk(pcm, used / 2, keep, stop)
                              : api::talk(pcm, used / 2, keep, stop) ? xz::Result::Ok
                                                                     : xz::Result::Failed;
                memset(question, 0, used);
                return result;
            });
        } else if (ok && used >= Rate * 2 / 4 && id == generation && !alarmOn) {
            state = Voice::Waiting;
            if (net::configured())
                answerSize = net::ask(question, used, answer, MaxOut);
            else {
                memcpy(answer, question, used);
                answerSize = used;
            }
            memset(question, 0, used);
            if (id == generation && !alarmOn)
                state = answerSize ? Voice::Playing : Voice::Failed;
            else
                state = Voice::Idle;
        } else {
            memset(question, 0, std::max(used, Block));
            state = ok ? Voice::TooShort : Voice::Failed;
        }
    }
}
void speaker(void *) {
    // This task is the sole writer to I2S. Timers work during an HTTPS request.
    int16_t beep[320], music[320];
    int applied = 55;
    for (int i = 0; i < 320; i++)
        beep[i] = i % 20 < 10 ? 3400 : -3400;
    for (;;) {
        int wanted = requestedVolume.load();
        if (applied != wanted) {
            board::volume(wanted);
            applied = wanted;
        }
        if (alarmOn) {
            if (state == Voice::Playing)
                state = Voice::Idle;
            for (int i = 0; i < 9 && alarmOn; i++)
                if (!board::play(beep, sizeof beep))
                    break;
            for (int i = 0; i < 40 && alarmOn; i++)
                pauseMs(20);
        } else if (state == Voice::Playing) {
            bool ok = true;
            for (int pos = 0; ok && !alarmOn;) {
                int have = answerSize;
                bool more = streaming;
                if (have - pos >= Block || (!more && pos < have)) {
                    int n = std::min(Block, have - pos);
                    ok = board::play(answer + pos, n);
                    pos += n;
                } else if (more)
                    pauseMs(5); // the codec plays silence meanwhile
                else
                    break;
            }
            while (streaming) // the network task still owns the buffer
                pauseMs(10);
            memset(answer, 0, answerSize);
            answerSize = 0;
            if (state == Voice::Playing)
                state = ok ? Voice::Idle : Voice::Failed;
        } else if (auto s = state.load(); (s == Voice::Idle || s >= Voice::Failed) &&
                                         radio::pull(music, 320)) {
            board::play(music, sizeof music);
        } else
            pauseMs(15);
    }
}
void sample() {
    if (state == Voice::Listening || state == Voice::Waiting || state == Voice::Playing || alarmOn)
        return;
    if (!sound || !recorder)
        state = Voice::NoAudio;
    else if (!net::connected())
        state = Voice::Offline;
    else {
        state = Voice::Waiting;
        sampling = true;
        xTaskNotifyGive(recorder);
    }
}
void ask() {
    if (state == Voice::Listening || state == Voice::Waiting || state == Voice::Playing)
        return;
    if (!sound || !recorder)
        state = Voice::NoAudio;
    else if (useXiaozhi && !net::connected())
        state = Voice::Offline;
    else if (useXiaozhi && xz::status() == Assistant::NeedCode)
        state = Voice::Setup;
    else if (!useXiaozhi && (api::ready() || net::configured()) && !net::connected())
        state = Voice::Offline;
    else {
        state = Voice::Listening;
        xTaskNotifyGive(recorder);
    }
}
} // namespace
extern "C" void app_main() {
    setenv("TZ", "ICT-7", 1);
    tzset();
    if (!board::init()) {
        ESP_LOGE("desk", "Board check failed. Verify model, FNK0104N, PSRAM and bus.");
        return;
    }
    net::setup();
    xz::start();
    api::start();
    sound = board::audio();
    if (sound) {
        question = (char *)heap_caps_malloc(MaxIn, MALLOC_CAP_SPIRAM);
        answer = (char *)heap_caps_malloc(MaxOut, MALLOC_CAP_SPIRAM);
        // Timers stay usable if the large voice buffers cannot be allocated.
        if (!question || !answer ||
            xTaskCreate(record, "record", 32768, nullptr, 5, &recorder) != pdPASS)
            recorder = nullptr;
        if (xTaskCreate(speaker, "speaker", 4096, nullptr, 5, nullptr) != pdPASS)
            sound = false;
    }
    if (!sound)
        ESP_LOGW("desk", "Audio unavailable, visual timer active");
    static Schedule schedule{};
    const bool readable = storage::load(schedule);
    static Screen view{}; // the games make it large for this stack
    storage::loadExtras(view.extras);
    storage::loadPicks(view.picks);
    view.amount = info::kinds[view.picks.base].amount;
    view.noStorage = !readable;
    useXiaozhi = schedule.data.options.protocol == 0;
    xz::enable(useXiaozhi);
    uint16_t *frames[3];
    for (auto &f : frames)
        if (!(f = (uint16_t *)heap_caps_malloc(480 * 320 * 2, MALLOC_CAP_SPIRAM))) {
            ESP_LOGE("desk", "No memory for the screen");
            return;
        }
    size_t fontLength;
    const unsigned char *font = board::font(fontLength);
    static Shell shell(view, schedule, panel, frames[0], frames[1], frames[2], font, fontLength);
    shell.begin();
    view.minutes = schedule.data.minutes;
    bool held = false;
    int64_t since = 0, changed = 0, retry = 0;
    time_t previous = -1;
    int brightness = -1;
    unsigned wifiSeen = ~0u, talkSeen = ~0u, apiSeen = ~0u, feedSeen = ~0u, updateSeen = ~0u, radioSeen = ~0u;
    bool bootReady = false, confirmed = false, wanted = false;
    const int64_t started = ms();
    int64_t touched = started;
    for (;;) {
        int64_t now = ms();
        time_t epoch = time(nullptr);
        if (!net::clockSet() || !trusted(epoch))
            epoch = 0;
        bool redraw = false;
        if (schedule.advance(now, epoch)) {
            ++generation;
            pressed = false;
            redraw = true;
        }
        auto &data = schedule.data;
        if (!board::held())
            bootReady = true;
        view.seed = esp_random();
        int x, y;
        const bool finger = board::finger(x, y);
        redraw |= shell.touch(finger, x, y, now, epoch);
        // BOOT asks from any page, or silences an alarm.
        const bool boot = bootReady && board::held();
        if (boot != held && now - since >= 30) {
            held = boot;
            since = now;
            if (boot && (data.ringing || data.missed))
                schedule.dismiss(), bootReady = false; // not a question as well
            else if (boot)
                view.resting = false;
            redraw = true;
        }
        const bool want = (held && bootReady) || shell.asking;
        if (want != wanted) {
            wanted = want;
            pressed = want && !data.ringing && !data.missed;
            if (pressed) {
                if (view.page != Page::Talk && !view.update.busy())
                    navigate(view, schedule, launch(Page::Talk), now, epoch);
                view.sheet = false;
                ask();
            }
            redraw = true;
        }
        if (view.action == Action::Scan)
            net::scan();
        if (view.action == Action::Join) {
            net::join(view.entry.ssid, view.entry.text);
            view.entry = Entry{}; // do not keep the password in the UI state
        }
        if (view.action == Action::Check)
            ota::check();
        if (view.action == Action::Install)
            ota::install();
        if (view.action == Action::Set) {
            api::set(view.entry.field, view.entry.text);
            view.entry = Entry{}; // do not keep the key in the UI state
        }
        if (view.action == Action::Probe)
            api::probe();
        if (view.action == Action::Web)
            api::web(!view.api.web);
        if (view.action == Action::Sample)
            sample();
        if (view.action == Action::Fetch)
            feed::refresh();
        if (view.action == Action::Forget)
            api::forget();
        view.action = Action::None;
        // Never both: each has its own page and port 80.
        api::serve((view.page == Page::Api || view.page == Page::Voices || (view.page == Page::Keys && view.entry.field >= 0)) &&
                   !useXiaozhi && net::connected());
        ota::serve(view.page == Page::Update && net::connected());
        const Page seen = view.visible();
        feed::tick(seen == Page::Weather, view.picks.city, seen == Page::Money);
        if (auto r = feed::revision(); r != feedSeen) {
            feedSeen = r;
            feed::snapshot(view.weather, view.money);
            redraw = redraw || seen == Page::Weather || seen == Page::Money;
        }
        if (auto r = ota::revision(); r != updateSeen) {
            updateSeen = r;
            ota::snapshot(view.update);
            redraw = true;
        }
        // A new image boots once on trial; the bootloader returns to the
        // previous one unless this loop keeps running for 20 s.
        if (!confirmed && now - started >= 20000) {
            ota::confirm();
            confirmed = true;
        }
        if (auto r = net::revision(); r != wifiSeen) {
            wifiSeen = r;
            net::snapshot(view.wifi);
            if (view.wifi.top >= view.wifi.count)
                view.wifi.top = 0;
            redraw = true;
        }
        if (useXiaozhi != (data.options.protocol == 0)) {
            useXiaozhi = data.options.protocol == 0;
            xz::enable(useXiaozhi);
            talkSeen = xz::revision() - 1, apiSeen = api::revision() - 1; // the other conversation
        }
        if (auto r = xz::revision(); useXiaozhi && r != talkSeen) {
            talkSeen = r;
            xz::snapshot(view.talk);
            redraw = true;
        }
        if (auto r = api::revision(); r != apiSeen) {
            apiSeen = r;
            Talk own;
            api::snapshot(view.api, own);
            if (!useXiaozhi)
                view.talk = own;
            redraw = true;
        }
        view.echo = !useXiaozhi && !view.api.ready && !net::configured();
        alarmOn = data.ringing != 0;
        auto voice = state.load();
        const bool talking = voice == Voice::Listening || voice == Voice::Waiting || voice == Voice::Playing;
        radio::hold(alarmOn || talking || view.update.busy());
        if (!radio::play(view.tuned))
            view.tuned = -1;
        if (auto r = radio::revision(); r != radioSeen) {
            radioSeen = r;
            radio::snapshot(view.radio);
            redraw = true;
        }
        if (view.extrasDirty) {
            view.extrasDirty = false;
            if (readable && !storage::saveExtras(view.extras))
                ESP_LOGW("desk", "Extras not saved");
        }
        if (view.picksDirty) {
            view.picksDirty = false;
            if (readable && !storage::savePicks(view.picks))
                ESP_LOGW("desk", "Choices not saved");
        }
        if (held || finger || talking || data.ringing || data.missed || view.update.busy())
            touched = now;
        if (int minutes = restMinutes[view.extras.rest]; minutes && !view.resting &&
                                                         now - touched >= minutes * 60000LL) {
            view.resting = true;
            redraw = true;
        }
        if (schedule.dirty && readable && now >= retry) {
            view.noStorage = !storage::commit(schedule);
            retry = view.noStorage ? now + 10000 : 0;
            redraw = true;
        }
        auto v = state.load();
        if (view.voice != v) {
            view.voice = v;
            changed = now;
            redraw = true;
        }
        if (v >= Voice::Failed && now - changed >= 3000)
            state.compare_exchange_strong(v, Voice::Idle);
        int left = schedule.remaining(now);
        if (redraw || epoch != previous || view.online != net::connected() || view.seconds != left ||
            view.ringing != data.ringing || view.missed != data.missed ||
            view.pending != schedule.pending()) {
            view.online = net::connected();
            view.clockReady = epoch != 0;
            localtime_r(&epoch, &view.now);
            view.info = data;
            view.seconds = left;
            view.pending = schedule.pending();
            view.localOnly = data.deadline == -1;
            view.ringing = data.ringing;
            view.missed = data.missed;
            view.nextAlarm = epoch ? schedule.nextAlarm() : 0;
            view.freeKb = int(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024);
            view.upMinutes = int((now - started) / 60000);
            shell.update(true);
            previous = epoch;
        }
        // Follows the sliders at once, without waiting for the picture.
        const auto &opts = data.options;
        requestedVolume = opts.volume;
        const int light = view.visible() == Page::Saver ? std::max(5, opts.brightness / 5) : opts.brightness;
        if (brightness != light) {
            brightness = light;
            board::brightness(brightness);
        }
        pauseMs(shell.touching() ? 2 : 10);
    }
}
