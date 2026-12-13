#include "ui.h"
#include <cstdio>

namespace {
constexpr unsigned ink = 0x101d31, paper = 0xf3f7fa, quiet = 0x9db3c9, aqua = 0x62e3cc, tile = 0x253a54,
                   gold = 0xffcf7a, red = 0xff967e;
struct Canvas {
    uint16_t *pixels;
    const unsigned char *font;
    size_t len;
    void put(int x, int y, unsigned c) {
        if (x < 0 || x >= 480 || y < 0 || y >= 320)
            return;
        uint16_t rgb = ((c >> 8) & 0xf800) | ((c >> 5) & 0x7e0) | ((c >> 3) & 31);
        pixels[480 * y + x] = __builtin_bswap16(rgb);
    }
    void box(int x, int y, int w, int h, int r, unsigned c) {
        for (int j = 0; j < h; ++j)
            for (int i = 0; i < w; ++i) {
                int a = std::max(0, r - 1 - std::min(i, w - i - 1)),
                    b = std::max(0, r - 1 - std::min(j, h - j - 1));
                if (a * a + b * b <= r * r)
                    put(x + i, y + j, c);
            }
    }
    int line(int x, int y, const char *s, unsigned color, unsigned bg, int size, bool print) {
        int pen = 0;
        while (*s) {
            unsigned c = (uint8_t)*s++;
            if (c >= 192) {
                int n = c >= 224 ? 2 : 1;
                c &= n == 2 ? 15 : 31;
                while (n-- && *s)
                    c = c * 64 + (*s++ & 63);
            }
            auto p = font;
            while ((font + len) - p >= 6) {
                int w = p[4], h = p[5];
                if ((font + len) - p < 6 + w * h / 2)
                    break;
                if (c == unsigned(p[0] + 256 * p[1]) && p[2] == size) {
                    if (print)
                        for (int j = 0; j < w * h; ++j) {
                            unsigned a = (p[6 + j / 2] >> (j % 2 ? 0 : 4)) & 15;
                            if (!a)
                                continue;
                            unsigned rgb = 0;
                            for (int shift = 0; shift < 24; shift += 8)
                                rgb |=
                                    ((((color >> shift) & 255) * a + ((bg >> shift) & 255) * (15 - a)) /
                                     15)
                                    << shift;
                            put(x + pen + j % w, y + j / w, rgb);
                        }
                    pen += p[3];
                    break;
                }
                p += 6 + w * h / 2;
            }
        }
        return pen;
    }
    void label(int cx, int cy, const char *s, unsigned color = paper, unsigned bg = ink,
               int size = 18) {
        int width = line(0, 0, s, color, bg, size, false);
        line(cx - width / 2, cy - (size * 2 / 3 + 1), s, color, bg, size, true);
    }
};
} // namespace
void draw(const desk::Screen &a, uint16_t *pixels, const unsigned char *font, size_t length) {
    using namespace desk;
    Canvas g{pixels, font, length};
    g.box(0, 0, 480, 320, 0, ink);
    char s[96];
    auto t = a.now;
    bool valid = t.tm_year >= 124 && t.tm_year <= 199;
    static const char *days[] = {"Chủ nhật", "Thứ hai", "Thứ ba", "Thứ tư",
                                 "Thứ năm",  "Thứ sáu", "Thứ bảy"};
    if (valid)
        snprintf(s, sizeof s, "%s   %02d / %02d / %04d", days[t.tm_wday], t.tm_mday, t.tm_mon + 1,
                 t.tm_year + 1900);
    else
        snprintf(s, sizeof s, "Đang đồng bộ giờ");
    g.line(16, 9, s, paper, ink, 18, true);
    g.box(353, 8, 111, 30, 13, tile);
    g.label(408, 23, a.online ? "Wi-Fi ON" : "Offline", a.online ? aqua : gold, tile);
    if (valid)
        snprintf(s, sizeof s, "%02d:%02d", t.tm_hour, t.tm_min);
    else
        snprintf(s, sizeof s, "--:--");
    g.label(218, 84, s, paper, ink, 76);
    if (valid) {
        snprintf(s, sizeof s, "%02d", t.tm_sec);
        g.label(365, 103, s, aqua);
        auto date = lunar(t.tm_year + 1900, t.tm_mon + 1, t.tm_mday);
        snprintf(s, sizeof s, "Âm lịch   %02d / %02d%s / %d", date.day, date.month,
                 date.leap ? " nhuận" : "", date.year);
        g.label(240, 146, s, gold);
    } else
        g.label(240, 146, "Cài Wi-Fi qua USB", gold);
    g.box(16, 179, 60, 54, 13, tile);
    g.box(201, 179, 60, 54, 13, tile);
    g.label(46, 206, "−", paper, tile);
    g.label(231, 206, "+", paper, tile);
    if (a.seconds)
        snprintf(s, sizeof s, "%02d:%02d", a.seconds / 60, a.seconds % 60);
    else
        snprintf(s, sizeof s, "%d phút", a.minutes);
    g.label(138, 206, s);
    unsigned color = a.ringing ? red : a.seconds ? gold : tile;
    g.box(275, 179, 189, 54, 13, color);
    g.label(369, 206,
            a.ringing   ? "Tắt chuông"
            : a.seconds ? "Hủy hẹn"
                        : "Hẹn giờ",
            color == tile ? paper : ink, color);
    static const char *state[] = {"Giữ để hỏi AI", "Đang nghe  •  Thả để gửi",  "Đang xử lý...",
                                  "Đang trả lời",  "Lỗi kết nối hoặc âm thanh", "Giữ lâu hơn để hỏi",
                                  "Chưa có Wi-Fi", "Cài API qua USB",           "Kiểm tra mic và loa"};
    unsigned fill = a.voice == Voice::Listening ? gold : aqua;
    g.box(16, 248, 448, 58, 17, fill);
    const char *caption = state[int(a.voice)];
    if (a.echo && a.voice == Voice::Idle)
        caption = "Giữ để thử mic và loa";
    if (a.echo && a.voice == Voice::Listening)
        caption = "Thả để nghe lại";
    if (a.echo && a.voice == Voice::Playing)
        caption = "Đang phát lại";
    g.label(240, 277, a.ringing ? "Hết giờ!" : caption, ink, fill);
}
