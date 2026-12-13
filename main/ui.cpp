#include "ui.h"
#include <cstdio>

namespace {
struct Canvas {
    uint16_t *pixels;
    const unsigned char *font;
    size_t len;
    unsigned paper, ink;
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
    void label(int cx, int cy, const char *s, unsigned color = 0xffffffff, unsigned bg = 0xffffffff,
               int size = 18) {
        if (color == 0xffffffff)
            color = paper;
        if (bg == 0xffffffff)
            bg = ink;
        int width = line(0, 0, s, color, bg, size, false);
        line(cx - width / 2, cy - (size * 2 / 3 + 1), s, color, bg, size, true);
    }
};
} // namespace
void draw(const desk::Screen &a, uint16_t *pixels, const unsigned char *font, size_t length) {
    using namespace desk;
    bool light = (a.visible() == Page::Options ? a.choices : a.info.options).light;
    unsigned ink = light ? 0xf4f7fb : 0x101d31, paper = light ? 0x14273e : 0xf3f7fa,
             tile = light ? 0xdde7f2 : 0x253a54, aqua = light ? 0x086b61 : 0x62e3cc,
             gold = light ? 0x95510b : 0xffcf7a, red = light ? 0xad3930 : 0xff967e;
    Canvas g{pixels, font, length, paper, ink};
    g.box(0, 0, 480, 320, 0, ink);
    char s[110];
    auto button = [&](int x, int y, int w, int h, const char *caption, unsigned fill) {
        g.box(x, y, w, h, 12, fill);
        g.label(x + w / 2, y + h / 2, caption, fill == tile ? paper : ink, fill);
    };
    auto foot = [&]() {
        button(16, 255, 215, 52, "Hủy", tile);
        button(249, 255, 215, 52, "Lưu", a.page == Page::Alarm && !a.edit.days ? tile : aqua);
    };
    auto timeText = [&](int minute) { snprintf(s, sizeof s, "%02d:%02d", minute / 60, minute % 60); };
    const char *weekdays[] = {"T2", "T3", "T4", "T5", "T6", "T7", "CN"};
    if (a.visible() == Page::Alert) {
        auto flags = a.ringing ? a.ringing : a.missed;
        g.label(240, 36, a.ringing ? "ĐẾN GIỜ" : "HẸN ĐÃ LỠ", a.ringing ? gold : red);
        int y = 86;
        if (flags & timerBit) {
            g.label(240, y, a.ringing ? "Đã hết giờ đếm ngược" : "Hẹn giờ đã kết thúc");
            y += 32;
        }
        if (flags & unanchoredBit) {
            g.label(240, y, "Hẹn trước khi có giờ đã bị ngắt");
            y += 32;
        }
        for (unsigned i = 0; i < slots; i++)
            if (flags & alarmBit(i)) {
                int m = a.info.alarms[i].minute;
                snprintf(s, sizeof s, "Báo thức %u    %02d:%02d", i + 1, m / 60, m % 60);
                g.label(240, y, s);
                y += 32;
            }
        button(16, 248, 448, 58, a.ringing ? "Tắt chuông" : "Đã xem", aqua);
        return;
    }
    if (a.page == Page::Menu) {
        button(16, 8, 99, 44, "Về", tile);
        g.label(266, 30, a.noStorage ? "Lỗi lưu Flash" : "Báo thức và cài đặt",
                a.noStorage ? red : paper);
        for (int i = 0; i < 3; i++) {
            const auto &alarm = a.info.alarms[i];
            int y = 61 + 60 * i;
            g.box(16, y, 448, 52, 12, tile);
            timeText(alarm.minute);
            g.label(69, y + 26, s, alarm.enabled ? aqua : paper, tile);
            for (int j = 0; j < 7; j++)
                g.label(139 + j * 35, y + 26, (alarm.days & (1 << j)) ? weekdays[j] : "-", paper, tile);
            g.label(412, y + 26, alarm.enabled ? "Bật" : "Tắt", alarm.enabled ? aqua : paper, tile);
        }
        button(16, 241, 448, 52, "Âm lượng và màn hình", aqua);
        return;
    }
    if (a.page == Page::Alarm) {
        const auto &e = a.edit;
        snprintf(s, sizeof s, "Báo thức %d", a.slot + 1);
        g.line(18, 16, s, paper, ink, 18, true);
        button(345, 9, 119, 45, e.enabled ? "Đang bật" : "Đang tắt", e.enabled ? aqua : tile);
        button(16, 68, 56, 69, "−", tile);
        button(161, 68, 56, 69, "+", tile);
        button(263, 68, 56, 69, "−", tile);
        button(408, 68, 56, 69, "+", tile);
        snprintf(s, sizeof s, "%02d giờ", e.minute / 60);
        g.label(116, 103, s);
        snprintf(s, sizeof s, "%02d phút", e.minute % 60);
        g.label(364, 103, s);
        g.label(240, 159,
                e.days ? (e.days == 127 ? "Mỗi ngày" : "Lặp lại vào các ngày đã chọn")
                       : "Chọn ít nhất một ngày",
                e.days ? aqua : red);
        for (int j = 0; j < 7; j++)
            button(18 + j * 64, 183, 60, 52, weekdays[j], (e.days & (1 << j)) ? aqua : tile);
        foot();
        return;
    }
    if (a.page == Page::Options) {
        g.label(240, 30, "Âm lượng và màn hình");
        for (int j = 0; j <= 1; j++) {
            int y = 61 + j * 62;
            g.line(18, y + 13, j ? "Độ sáng" : "Âm lượng", paper, ink, 18, true);
            button(245, y, 59, 53, "−", tile);
            button(405, y, 59, 53, "+", tile);
            snprintf(s, sizeof s, "%d%%", j ? a.choices.brightness : a.choices.volume);
            g.label(354, y + 26, s, a.choices.volume || j ? paper : red);
        }
        g.line(18, 198, "Giao diện", paper, ink, 18, true);
        button(245, 185, 219, 53, light ? "Sáng" : "Tối", tile);
        foot();
        return;
    }
    auto t = a.now;
    static const char *days[] = {"Chủ nhật", "Thứ hai", "Thứ ba", "Thứ tư",
                                 "Thứ năm",  "Thứ sáu", "Thứ bảy"};
    if (a.clockReady)
        snprintf(s, sizeof s, "%s   %02d / %02d / %04d", days[t.tm_wday], t.tm_mday, t.tm_mon + 1,
                 t.tm_year + 1900);
    else
        snprintf(s, sizeof s, "Đang chờ đồng bộ giờ");
    g.line(16, 9, s, paper, ink, 18, true);
    g.box(353, 8, 111, 30, 13, tile);
    g.label(408, 23, a.online ? "Wi-Fi ON" : "Offline", a.online ? aqua : gold, tile);
    if (a.clockReady)
        snprintf(s, sizeof s, "%02d:%02d", t.tm_hour, t.tm_min);
    else
        snprintf(s, sizeof s, "--:--");
    g.label(218, 84, s, paper, ink, 76);
    if (a.clockReady) {
        snprintf(s, sizeof s, "%02d", t.tm_sec);
        g.label(365, 103, s, aqua);
    }
    if (a.noStorage)
        g.label(240, 146, "Lỗi Flash • Chưa lưu được thay đổi", red);
    else if (a.pending)
        g.label(240, 146, "Chờ giờ từ Wi-Fi hoặc USB để khôi phục", gold);
    else if (a.localOnly)
        g.label(240, 146, "Chưa có giờ • Hẹn chỉ chạy khi có điện", gold);
    else if (a.clockReady) {
        auto date = lunar(t.tm_year + 1900, t.tm_mon + 1, t.tm_mday);
        snprintf(s, sizeof s, "Âm lịch   %02d / %02d%s / %d", date.day, date.month,
                 date.leap ? " nhuận" : "", date.year);
        g.label(240, 146, s, gold);
    } else
        g.label(240, 146, "Kết nối Wi-Fi hoặc đặt giờ qua USB", gold);
    if (a.seconds || a.pending) {
        g.box(16, 179, 245, 54, 12, tile);
        if (a.pending)
            snprintf(s, sizeof s, "Chờ đồng bộ");
        else
            snprintf(s, sizeof s, "Còn  %02d:%02d", a.seconds / 60, a.seconds % 60);
        g.label(138, 206, s, paper, tile);
        button(275, 179, 189, 54, "Hủy hẹn", gold);
    } else {
        button(16, 179, 60, 54, "−", tile);
        button(201, 179, 60, 54, "+", tile);
        snprintf(s, sizeof s, "%d phút", a.minutes);
        g.label(138, 206, s);
        button(275, 179, 189, 54, "Hẹn giờ", tile);
    }
    static const char *state[] = {"Giữ để hỏi AI", "Đang nghe • Thả để gửi",    "Đang xử lý...",
                                  "Đang trả lời",  "Lỗi kết nối hoặc âm thanh", "Giữ lâu hơn để hỏi",
                                  "Chưa có Wi-Fi", "Cài API qua USB",           "Kiểm tra mic và loa"};
    const char *caption = state[int(a.voice)];
    if (a.echo && a.voice == Voice::Idle)
        caption = "Giữ để thử mic và loa";
    if (a.echo && a.voice == Voice::Listening)
        caption = "Thả để nghe lại";
    if (a.echo && a.voice == Voice::Playing)
        caption = "Đang phát lại";
    button(16, 248, 317, 58, caption, a.voice == Voice::Listening ? gold : aqua);
    button(345, 248, 119, 58, "Cài đặt", tile);
}
