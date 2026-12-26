// Draws every page in both orientations, checks its captions and touch areas,
// and writes previews: NAME.raw (480 x 320) and NAME-tall.raw (320 x 480).
#include "ui.h"
#undef NDEBUG
#include <cassert>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>
using namespace desk;
int main() {
    std::ifstream f("main/deskfont.bin", std::ios::binary);
    std::vector<unsigned char> font(std::istreambuf_iterator<char>(f), {});
    assert(!font.empty());
    static Screen a{};
    a.now.tm_hour = 15, a.now.tm_min = 32, a.now.tm_sec = 9;
    a.now.tm_year = 126, a.now.tm_mon = 11, a.now.tm_mday = 13;
    a.online = a.clockReady = true;
    a.talk.status = Assistant::Ready;
    snprintf(a.update.running, sizeof a.update.running, "0.7.0");
    snprintf(a.wifi.current, sizeof a.wifi.current, "Nha Tang 2");
    a.info.alarms[0] = {0, 420, 31, 1};
    a.info.alarms[2] = {0, 1080, 96, 0};
    a.nextAlarm = 1797206400;
    a.freeKb = 142, a.upMinutes = 1503, a.fps = 41;
    std::vector<uint16_t> pixels(480 * 320), wall(480 * 320);
    int bad = 0, drawn = 0;
    auto render = [&](const std::string &name) {
        for (uint8_t turn : {0, 1}) {
            a.extras.turn = turn;
            const int W = a.width(), H = a.height();
            paintWall(wall.data(), W, H, a.info.options.light);
            std::string full = name + (turn ? "-tall" : "");
            if (int n = draw(a, wall.data(), pixels.data(), font.data(), font.size()))
                printf("%s: %d captions do not fit\n", full.c_str(), n), ++bad;
            std::ofstream(full + ".raw", std::ios::binary).write((char *)pixels.data(), pixels.size() * 2);
            ++drawn;
            // Touch areas stay on the screen, are big enough and never overlap.
            std::vector<Zone> zones;
            walk(a, [](const Zone &z, void *p) { static_cast<std::vector<Zone> *>(p)->push_back(z); }, &zones);
            for (size_t i = 0; i < zones.size(); i++) {
                const Zone &z = zones[i];
                bool ok = z.x >= 0 && z.y >= 0 && z.x + z.w <= W && z.y + z.h <= H && z.w >= 30 && z.h >= 30;
                for (size_t j = 0; j < i; j++) {
                    const Zone &o = zones[j];
                    ok &= z.x >= o.x + o.w || o.x >= z.x + z.w || z.y >= o.y + o.h || o.y >= z.y + z.h;
                }
                if (!ok)
                    printf("%s: touch area %d at %d,%d %dx%d\n", full.c_str(), int(z.key), z.x, z.y, z.w, z.h), ++bad;
                assert(!ok || find(a, z.x + z.w / 2, z.y + z.h / 2).key == z.key);
            }
        }
        a.extras.turn = 0;
    };
    auto both = [&](const std::string &name) {
        render(name);
        a.info.options.light = 1;
        render(name + "-light");
        a.info.options.light = 0;
    };
    both("home");
    a.home = 1;
    both("apps");
    a.home = 0;
    a.tuned = a.radio.station = 5;
    a.radio.state = Tune::Playing;
    a.seconds = 754;
    a.sheet = true;
    both("centre");
    a.sheet = false;
    render("home-busy");
    a.page = Page::Timer;
    a.info.deadline = 1;
    render("timer-running");
    a.seconds = 0, a.info.deadline = 0;
    a.minutes = 120;
    render("timer");
    a.page = Page::Alarms;
    both("alarms");
    a.page = Page::Alarm;
    a.edit = a.info.alarms[0];
    render("alarm");
    a.page = Page::Calendar;
    both("calendar");
    a.month = 5; // six rows
    render("calendar-other");
    a.page = Page::Settings;
    both("settings");
    a.page = Page::Display;
    render("display");
    a.info.options.volume = 0;
    a.info.options.brightness = 10;
    render("display-low");
    a.info.options = {};
    a.page = Page::Talk;
    render("talk");
    snprintf(a.talk.code, sizeof a.talk.code, "482915");
    a.talk.status = Assistant::NeedCode;
    render("activate");
    a.talk.status = Assistant::Ready;
    a.voice = Voice::Playing;
    snprintf(a.talk.heard, sizeof a.talk.heard, "Hôm nay thời tiết Hà Nội thế nào?");
    snprintf(a.talk.reply, sizeof a.talk.reply,
             "Hôm nay Hà Nội trời nhiều mây, nhiệt độ khoảng mười tám đến hai mươi ba độ, "
             "chiều tối có thể có mưa phùn nhẹ, bạn nhớ mang theo áo khoác nhé.");
    both("chat");
    for (int i = 0; i <= int(Voice::NoAudio); i++) {
        a.voice = Voice(i);
        render("voice");
    }
    a.voice = Voice::Idle;
    // The custom API: remembered conversation, a long answer, its settings.
    a.info.options.protocol = 1;
    a.api.ready = true;
    a.talk.turns = 10;
    both("chat-own");
    std::string longest;
    while (longest.size() < 440)
        longest += "Câu trả lời này khá dài và vẫn phải đọc được. ";
    snprintf(a.talk.reply, sizeof a.talk.reply, "%s", longest.c_str());
    render("chat-long");
    a.page = Page::Api;
    snprintf(a.api.address, sizeof a.api.address, "http://192.168.100.123");
    snprintf(a.api.code, sizeof a.api.code, "482915");
    const char *values[] = {"https://api.openai.com/v1", "••••x7Qa", "gpt-4o-mini", "alloy", "", "", "whisper-1", "tts-1"};
    for (int i = 0; i < ai::fields; i++)
        snprintf(a.api.value[i], sizeof a.api.value[i], "%s", values[i]);
    a.api.web = true;
    both("api");
    a.page = Page::Voices;
    both("voices"); // a model typed by hand
    snprintf(a.api.value[ai::Tts], sizeof a.api.value[ai::Tts], "%s", ai::presets[0].model);
    for (int i = 0; i <= int(Voice::NoAudio); i++) {
        a.voice = Voice(i);
        render("voices-state");
    }
    a.voice = Voice::Idle;
    both("voices");
    a.page = Page::Api;
    snprintf(a.api.note, sizeof a.api.note, "Trò chuyện, nghe được • Đọc: Sai URL hoặc model (404): The model does not exist or you do not have access to it");
    snprintf(a.api.value[4], sizeof a.api.value[4], "https://mot-nha-cung-cap-khac.example.com/openai/v1");
    render("api-failed");
    a.page = Page::Voices;
    render("voices-failed");
    a.page = Page::Keys;
    for (int i = 0; i < ai::fields; i++) {
        a.entry.field = int8_t(i);
        snprintf(a.entry.text, sizeof a.entry.text, "%s", std::string(ai::room[i], 'W').c_str());
        for (bool bad : {false, true}) {
            a.entry.invalid = a.entry.hide = bad;
            render("api-keys");
        }
    }
    a.entry = Entry{};
    a.info.options.protocol = 0;
    a.page = Page::Api;
    render("api-xiaozhi");
    a.page = Page::Update;
    snprintf(a.update.address, sizeof a.update.address, "http://192.168.100.123");
    snprintf(a.update.latest, sizeof a.update.latest, "0.7.4");
    a.update.percent = 42;
    for (int i = 0; i <= int(Upgrade::BadFile); i++) {
        a.update.state = Upgrade(i);
        render(a.update.state == Upgrade::Available ? "update" : a.update.state == Upgrade::Receiving ? "update-progress" : "update-other");
    }
    a.update.state = Upgrade::Available;
    a.page = Page::Settings;
    render("settings-update");
    a.update.state = Upgrade::Idle;
    a.page = Page::Wifi;
    const char *names[] = {"Nha Tang 2", "Cafe Sach", "VNPT-5G-Emoji\xF0\x9F\x98\x80", "Khach",
                           "Mot ten mang that la dai 32 ky t", "Van phong", "TP-Link_2F"};
    for (int i = 0; i < 7; i++) {
        snprintf(a.wifi.list[i].ssid, sizeof a.wifi.list[i].ssid, "%s", names[i]);
        a.wifi.list[i].rssi = int8_t(-48 - 6 * i);
        a.wifi.list[i].secure = i != 3;
    }
    a.wifi.count = 9;
    a.wifi.link = Link::Connected;
    both("wifi");
    snprintf(a.wifi.target, sizeof a.wifi.target, "%s", names[4]);
    for (int i = 0; i <= int(Outcome::Failed); i++) {
        a.wifi.outcome = Outcome(i);
        render("wifi-other");
    }
    a.wifi.outcome = Outcome::None;
    a.page = Page::Keys;
    snprintf(a.entry.ssid, sizeof a.entry.ssid, "Cafe Sach");
    snprintf(a.entry.text, sizeof a.entry.text, "matkhau@2026");
    both("keys");
    for (int i = 1; i < 4; i++) {
        a.entry.layer = uint8_t(i);
        a.entry.hide = a.entry.invalid = i == 1;
        a.entry.naming = i == 3;
        render("keys-other");
    }
    a.page = Page::Radio;
    both("radio");
    a.radio.state = Tune::Retrying;
    render("radio-other");
    a.radio.state = Tune::Playing;
    a.resting = true;
    render("rest");
    a.resting = false;
    a.page = Page::Rest;
    render("rest-settings");
    a.page = Page::About;
    render("about");
    a.extras.best = 5312;
    a.page = Page::Merge;
    a.merge.started = a.merge.canUndo = true;
    a.merge.score = 4120;
    const uint8_t demo[4][5] = {{1, 0, 2, 1, 0}, {3, 2, 0, 4, 1}, {5, 6, 3, 2, 0}, {10, 9, 8, 7, 4}};
    memcpy(a.merge.cell, demo, sizeof demo);
    both("merge");
    a.merge.cell[0][0] = 17; // six digits
    a.merge.over = a.sure = true;
    render("merge-other");
    a.sure = false;
    a.page = Page::Sudoku;
    a.sudoku.begin(2026);
    uint8_t answer[81];
    memcpy(answer, a.sudoku.given, 81);
    games::Solver().solve(answer, 1);
    for (int i = 0, n = 0; i < 81 && n < 9; i++)
        if (!a.sudoku.given[i]) {
            a.sudoku.selected = int8_t(i);
            a.sudoku.put(++n == 9 ? answer[i] % 9 + 1 : answer[i]); // the last one is wrong
        }
    both("sudoku");
    a.sudoku.solved = true;
    render("sudoku-other");
    a.missed = 1 | 2 | 8 | 16;
    render("missed");
    a.missed = 0, a.ringing = 1 | 2 | 4 | 8;
    render("alarm-ringing");
    // Nothing set up yet, and every message at once.
    a = Screen{};
    a.pending = a.noStorage = true;
    render("first");
    a.sheet = true;
    render("first-centre");
    a.sheet = false;
    for (Page p : {Page::Calendar, Page::Wifi, Page::Talk, Page::Timer, Page::Settings, Page::About, Page::Update}) {
        a.page = p;
        render("first-other");
    }
    a.info.options.protocol = 1;
    for (Page p : {Page::Api, Page::Talk}) {
        a.page = p;
        a.echo = true;
        render("first-own");
    }
    a.resting = true;
    render("first-rest");
    if (bad)
        return 1;
    printf("%d pictures: captions and touch areas fit in both orientations\n", drawn);
}
