#include "ui.h"
#include <fstream>
#include <vector>
int main() {
    std::ifstream f("main/deskfont.bin", std::ios::binary);
    std::vector<unsigned char> font(std::istreambuf_iterator<char>(f), {});
    if (font.empty())
        return 1;
    desk::Screen a{};
    a.now = {};
    a.now.tm_hour = 15;
    a.now.tm_min = 32;
    a.now.tm_sec = 9;
    a.now.tm_year = 126;
    a.now.tm_mon = 11;
    a.now.tm_mday = 13;
    a.online = true;
    std::vector<uint16_t> pixels(480 * 320);
    draw(a, pixels.data(), font.data(), font.size());
    std::ofstream("screen.raw", std::ios::binary).write((char *)pixels.data(), pixels.size() * 2);
}
