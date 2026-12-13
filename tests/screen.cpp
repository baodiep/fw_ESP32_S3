#include "ui.h"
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
    a.page = desk::Page::Home;
    a.online = a.clockReady = false;
    a.pending = true;
    render("pending.raw");
    a.missed = 1 | 4;
    render("missed.raw");
}
