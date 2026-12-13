#include "board.h"
#include "network.h"
#include "esp_timer.h"
#include "esp_log.h"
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
std::atomic_uint generation{};
TaskHandle_t recorder;
char *question, *answer;
int answerSize;
bool sound;
int64_t ms() {
    return esp_timer_get_time() / 1000;
}
void pauseMs(int n) {
    vTaskDelay(pdMS_TO_TICKS(n));
}

void record(void *) {
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        auto id = generation.load();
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
        if (ok && used >= Rate * 2 / 4 && id == generation && !alarmOn) {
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
    int16_t beep[320];
    for (int i = 0; i < 320; i++)
        beep[i] = i % 20 < 10 ? 3400 : -3400;
    for (;;) {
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
            for (int pos = 0; pos < answerSize && !alarmOn && ok; pos += Block)
                ok = board::play(answer + pos, std::min(Block, answerSize - pos));
            memset(answer, 0, answerSize);
            state = ok ? Voice::Idle : Voice::Failed;
        } else
            pauseMs(15);
    }
}
void ask() {
    if (state == Voice::Listening || state == Voice::Waiting || state == Voice::Playing)
        return;
    if (!sound || !recorder)
        state = Voice::NoAudio;
    else if (net::configured() && !net::connected())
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
    sound = board::audio();
    if (sound) {
        question = (char *)heap_caps_malloc(MaxIn, MALLOC_CAP_SPIRAM);
        answer = (char *)heap_caps_malloc(MaxOut, MALLOC_CAP_SPIRAM);
        // Timers stay usable if the large voice buffers cannot be allocated.
        if (!question || !answer ||
            xTaskCreate(record, "record", 10240, nullptr, 5, &recorder) != pdPASS)
            recorder = nullptr;
        if (xTaskCreate(speaker, "speaker", 4096, nullptr, 5, nullptr) != pdPASS)
            sound = false;
    }
    if (!sound)
        ESP_LOGW("desk", "Audio unavailable, visual timer active");
    Screen view{};
    view.echo = !net::configured();
    Timer timer;
    Key last = Key::None, candidate = Key::None;
    int64_t since = 0, changed = 0, ringStart = 0;
    time_t previous = -1;
    bool bootReady = false;
    for (;;) {
        int64_t now = ms();
        bool redraw = false;

        if (timer.tick(now)) {
            ++generation;
            alarmOn = true;
            ringStart = now;
            pressed = false;
            redraw = true;
        }
        if (timer.ringing && now - ringStart >= 60000) {
            alarmOn = false;
            timer.set(now, 0);
            redraw = true;
        }
        if (!board::held())
            bootReady = true;
        Key k = bootReady && board::held() ? Key::Ask : board::touch();
        if (k != candidate) {
            candidate = k;
            since = now;
        }
        if (k != last && now - since >= 30) {
            pressed = k == Key::Ask && !timer.ringing;
            if (last == Key::None && k != Key::None) {
                if (timer.ringing) {
                    alarmOn = false;
                    timer.set(now, 0);
                } else if (k == Key::Ask)
                    ask();
                else if (k == Key::Start)
                    timer.set(now, timer.deadline ? 0 : view.minutes * 60);
                else if (!timer.deadline)
                    view.minutes = std::clamp(view.minutes + (k == Key::Plus ? 1 : -1), 1, 120);
                redraw = true;
            }
            last = k;
        }
        time_t epoch = time(nullptr);
        auto v = state.load();
        if (view.voice != v) {
            view.voice = v;
            changed = now;
            redraw = true;
        }
        if (v >= Voice::Failed && now - changed >= 3000)
            state.compare_exchange_strong(v, Voice::Idle);
        int left = timer.remaining(now);
        if (redraw || epoch != previous || view.online != net::connected() || view.seconds != left) {
            view.online = net::connected();
            localtime_r(&epoch, &view.now);
            view.seconds = left;
            view.ringing = timer.ringing;
            board::show(view);
            previous = epoch;
        }
        pauseMs(12);
    }
}
