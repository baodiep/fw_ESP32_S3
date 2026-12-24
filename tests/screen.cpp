#include "ui.h"
#include <cstdio>
#include <cstring>
#include <fstream>
#include <vector>
int main() {
    std::ifstream f("main/deskfont.bin", std::ios::binary);
    std::vector<unsigned char> font(std::istreambuf_iterator<char>(f), {});
    if (font.empty())
        return 1;
    desk::Screen a{};
    a.now.tm_hour = 15;
    a.now.tm_min = 32;
    a.now.tm_sec = 9;
    a.now.tm_year = 126;
    a.now.tm_mon = 11;
    a.now.tm_mday = 13;
    a.online = a.clockReady = true;
    std::vector<uint16_t> pixels(480 * 320);
    auto render = [&](const char *name) {
        draw(a, pixels.data(), font.data(), font.size());
        std::ofstream(name, std::ios::binary).write((char *)pixels.data(), pixels.size() * 2);
    };
    a.info.alarms[0] = {0, 420, 31, 1};
    render("screen.raw");
    a.page = desk::Page::Menu;
    render("menu.raw");
    a.page = desk::Page::Alarm;
    a.edit = a.info.alarms[0];
    render("alarm.raw");
    a.page = desk::Page::Options;
    a.choices.light = 1;
    render("options.raw");
    a.choices.light = 0;
    a.choices.protocol = 1;
    render("options-custom.raw");
    a.choices.protocol = 0;
    a.page = desk::Page::Update;
    snprintf(a.update.running, sizeof a.update.running, "0.5.0");
    snprintf(a.update.latest, sizeof a.update.latest, "0.5.1");
    snprintf(a.update.address, sizeof a.update.address, "http://192.168.1.23");
    a.update.state = desk::Upgrade::Available;
    render("update.raw");
    a.update.state = desk::Upgrade::Receiving;
    a.update.percent = 42;
    render("update-progress.raw");
    a.update = {};
    a.page = desk::Page::Home;
    a.talk.status = desk::Assistant::NeedCode;
    snprintf(a.talk.code, sizeof a.talk.code, "482915");
    render("activate.raw");
    a.talk.status = desk::Assistant::Ready;
    a.voice = desk::Voice::Playing;
    snprintf(a.talk.heard, sizeof a.talk.heard, "Hôm nay thời tiết Hà Nội thế nào?");
    snprintf(a.talk.reply, sizeof a.talk.reply,
             "Hôm nay Hà Nội trời nhiều mây, nhiệt độ khoảng mười tám đến hai mươi ba độ, "
             "chiều tối có thể có mưa phùn nhẹ, bạn nhớ mang theo áo khoác nhé.");
    render("chat.raw");
    a.voice = desk::Voice::Idle;
    a.talk = {};
    a.page = desk::Page::Home;
    a.online = a.clockReady = false;
    a.pending = true;
    render("pending.raw");
    a.missed = 1 | 4;
    render("missed.raw");
    a.missed = 0;
    a.pending = false;
    a.choices.light = 0;
    render("nowifi.raw");
    a.online = true;
    a.page = desk::Page::Wifi;
    const char *names[] = {"Nha Tang 2", "Cafe Sach", "VNPT-5G-Emoji\xF0\x9F\x98\x80", "Khach"};
    for (int i = 0; i < 4; i++) {
        snprintf(a.wifi.list[i].ssid, sizeof a.wifi.list[i].ssid, "%s", names[i]);
        a.wifi.list[i].rssi = int8_t(-48 - 10 * i);
        a.wifi.list[i].secure = i != 3;
    }
    a.wifi.count = 6;
    a.wifi.link = desk::Link::Connected;
    snprintf(a.wifi.current, sizeof a.wifi.current, "Nha Tang 2");
    render("wifi.raw");
    a.page = desk::Page::Keys;
    snprintf(a.entry.ssid, sizeof a.entry.ssid, "Cafe Sach");
    snprintf(a.entry.text, sizeof a.entry.text, "matkhau@2026");
    render("keys.raw");
    a.page = desk::Page::Apps;
    a.extras.best = 5312;
    render("apps.raw");
    a.page = desk::Page::Radio;
    a.tuned = a.radio.station = 5;
    a.radio.state = desk::Tune::Playing;
    render("radio.raw");
    a.page = desk::Page::Home;
    a.clockReady = true;
    a.minutes = 120;
    render("home-radio.raw");
    a.resting = true;
    render("rest.raw");
    a.resting = false;
    a.page = desk::Page::Rest;
    render("rest-settings.raw");
    a.page = desk::Page::Merge;
    a.merge.started = a.merge.canUndo = true;
    a.merge.score = 4120;
    const uint8_t demo[4][5] = {{1, 0, 2, 1, 0}, {3, 2, 0, 4, 1}, {5, 6, 3, 2, 0}, {10, 9, 8, 7, 4}};
    memcpy(a.merge.cell, demo, sizeof demo);
    render("merge.raw");
    a.info.options.light = 1;
    render("merge-light.raw");
    a.info.options.light = 0;
    a.page = desk::Page::Sudoku;
    a.sudoku.begin(2026);
    uint8_t answer[81];
    memcpy(answer, a.sudoku.given, 81);
    games::Solver().solve(answer, 1);
    for (int i = 0, n = 0; i < 81 && n < 9; i++)
        if (!a.sudoku.given[i]) {
            a.sudoku.selected = int8_t(i);
            a.sudoku.put(++n == 9 ? answer[i] % 9 + 1 : answer[i]); // the last one is wrong
        }
    render("sudoku.raw");
    a.info.options.light = 1;
    render("sudoku-light.raw");
}
