#include "ui.h"
#include <cstdio>
#include <cstring>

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
    const unsigned char *glyph(unsigned c, int size) const {
        auto p = font;
        while ((font + len) - p >= 6) {
            int w = p[4], h = p[5];
            if ((font + len) - p < 6 + w * h / 2)
                break;
            if (c == unsigned(p[0] + 256 * p[1]) && p[2] == size)
                return p;
            p += 6 + w * h / 2;
        }
        return nullptr;
    }
    static unsigned decode(const char *&s) {
        unsigned c = (uint8_t)*s++;
        if (c >= 192) {
            int n = c >= 224 ? 2 : 1;
            c &= n == 2 ? 15 : 31;
            while (n-- && (*s & 0xc0) == 0x80)
                c = c * 64 + (*s++ & 63);
        }
        return c;
    }
    int line(int x, int y, const char *s, unsigned color, unsigned bg, int size, bool print) {
        int pen = 0;
        while (*s) {
            unsigned c = decode(s);
            // Network names may hold characters the packed font lacks.
            auto p = glyph(c, size);
            if (!p)
                p = glyph('?', size);
            if (!p)
                continue;
            int w = p[4], h = p[5];
            if (print)
                for (int j = 0; j < w * h; ++j) {
                    unsigned a = (p[6 + j / 2] >> (j % 2 ? 0 : 4)) & 15;
                    if (!a)
                        continue;
                    unsigned rgb = 0;
                    for (int shift = 0; shift < 24; shift += 8)
                        rgb |= ((((color >> shift) & 255) * a + ((bg >> shift) & 255) * (15 - a)) / 15)
                               << shift;
                    put(x + pen + j % w, y + j / w, rgb);
                }
            pen += p[3];
        }
        return pen;
    }
    // Copies `s` into `out`, cut to `width` pixels. `tail` keeps the end,
    // as in a text field, otherwise the start is kept.
    void fit(const char *s, char *out, size_t cap, int width, bool tail, int size = 18) {
        snprintf(out, cap, "%s", s);
        if (line(0, 0, out, 0, 0, size, false) <= width)
            return;
        const char *dots = "…";
        int room = width - line(0, 0, dots, 0, 0, size, false);
        if (tail) {
            const char *p = s;
            while (*p && line(0, 0, p, 0, 0, size, false) > room) {
                decode(p);
            }
            snprintf(out, cap, "%s%s", dots, p);
        } else {
            size_t n = strlen(out);
            while (n) {
                out[n] = 0;
                if (line(0, 0, out, 0, 0, size, false) <= room)
                    break;
                // Step back over a whole UTF-8 sequence.
                do
                    n--;
                while (n && (out[n] & 0xc0) == 0x80);
            }
            snprintf(out + strlen(out), cap - strlen(out), "%s", dots);
        }
    }
    // Prints up to `lines` lines of word-wrapped text; the last one ends in
    // "…" when the text does not fit.
    void wrap(int x, int y, int width, const char *s, int lines, unsigned color, unsigned bg) {
        char row[256];
        for (int i = 0; i < lines && *s; ++i) {
            while (*s == ' ')
                ++s;
            const char *end = nullptr;
            for (const char *q = s;;) {
                while (*q == ' ')
                    ++q;
                while (*q && *q != ' ')
                    ++q;
                size_t n = q - s;
                if (n >= sizeof row)
                    break;
                memcpy(row, s, n);
                row[n] = 0;
                if (line(0, 0, row, 0, 0, 18, false) > width)
                    break;
                end = q;
                if (!*q)
                    break;
            }
            if (!end || (i == lines - 1 && *end)) {
                fit(s, row, sizeof row, width, false);
                line(x, y + i * 26, row, color, bg, 18, true);
                return;
            }
            memcpy(row, s, end - s);
            row[end - s] = 0;
            line(x, y + i * 26, row, color, bg, 18, true);
            s = end;
        }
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
    const bool saver = a.visible() == Page::Saver;
    bool light = !saver && (a.visible() == Page::Options ? a.choices : a.info.options).light;
    unsigned ink = saver ? 0x000000 : light ? 0xf4f7fb : 0x101d31, paper = light ? 0x14273e : 0xf3f7fa,
             tile = light ? 0xdde7f2 : 0x253a54, aqua = light ? 0x086b61 : 0x62e3cc,
             gold = light ? 0x95510b : 0xffcf7a, red = light ? 0xad3930 : 0xff967e;
    Canvas g{pixels, font, length, paper, ink};
    g.box(0, 0, 480, 320, 0, ink);
    char s[320];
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
    static const char *days[] = {"Chủ nhật", "Thứ hai", "Thứ ba", "Thứ tư",
                                 "Thứ năm",  "Thứ sáu", "Thứ bảy"};
    const bool tuned = a.radio.station >= 0 && a.radio.station < stationCount;
    if (saver) {
        const auto &t = a.now;
        if (a.clockReady) {
            timeText(t.tm_hour * 60 + t.tm_min);
            g.label(240, 108, s, paper, ink, 130);
            snprintf(s, sizeof s, "%s, %02d / %02d / %04d", days[t.tm_wday], t.tm_mday, t.tm_mon + 1,
                     t.tm_year + 1900);
            g.label(240, 208, s);
            auto date = lunar(t.tm_year + 1900, t.tm_mon + 1, t.tm_mday);
            snprintf(s, sizeof s, "Âm lịch %02d / %02d%s", date.day, date.month, date.leap ? " nhuận" : "");
            g.label(240, 240, s, gold);
        } else
            g.label(240, 108, "--:--", paper, ink, 130);
        if (a.seconds) {
            snprintf(s, sizeof s, "Hẹn giờ còn %02d:%02d", a.seconds / 60, a.seconds % 60);
            g.label(240, 284, s, aqua);
        } else if (tuned && a.tuned >= 0) {
            snprintf(s, sizeof s, "Đang phát %s", stations[a.radio.station].name);
            g.label(240, 284, s, aqua);
        }
        return;
    }
    if (a.page == Page::Apps) {
        button(16, 8, 99, 44, "Về", tile);
        g.label(266, 30, "Tiện ích");
        auto card = [&](int i, const char *title, const char *note, bool active) {
            int x = 16 + i % 2 * 230, y = 64 + i / 2 * 124;
            unsigned fill = active ? aqua : tile;
            g.box(x, y, 218, 116, 14, fill);
            g.label(x + 109, y + 44, title, active ? ink : paper, fill);
            g.label(x + 109, y + 76, note, active ? ink : gold, fill);
        };
        card(0, "Radio Việt Nam", a.tuned >= 0 ? stations[a.tuned].name : "12 kênh", a.tuned >= 0);
        snprintf(s, sizeof s, "Kỷ lục %lu", (unsigned long)a.extras.best);
        card(1, "Gộp số", s, false);
        card(2, "Sudoku", a.sudoku.started && !a.sudoku.solved ? "Chơi tiếp" : "Ván mới", false);
        int rest = restMinutes[a.extras.rest];
        snprintf(s, sizeof s, rest ? "Sau %d phút" : "Đang tắt", rest);
        card(3, "Màn hình nghỉ", s, false);
        return;
    }
    if (a.page == Page::Radio) {
        button(16, 8, 99, 44, "Về", tile);
        g.label(230, 30, "Radio Việt Nam");
        button(345, 8, 119, 44, "Dừng", a.tuned >= 0 ? gold : tile);
        const char *status = "Chọn kênh để nghe";
        unsigned color = paper;
        if (a.radio.state == Tune::NoMemory)
            status = "Không đủ bộ nhớ để phát", color = red;
        else if (a.tuned >= 0 && !a.online)
            status = "Chưa có Wi-Fi", color = red;
        else if (a.tuned >= 0 && a.radio.state == Tune::Playing) {
            snprintf(s, sizeof s, "Đang phát %s", stations[a.tuned].name);
            status = s, color = aqua;
        } else if (a.tuned >= 0 && a.radio.state == Tune::Retrying)
            status = "Kênh không phản hồi • Đang thử lại", color = red;
        else if (a.tuned >= 0)
            status = "Đang kết nối...", color = gold;
        g.label(240, 72, status, color);
        for (int i = 0; i < stationCount; i++)
            button(16 + i % 3 * 152, 92 + i / 3 * 44, 144, 40, stations[i].name, i == a.tuned ? aqua : tile);
        button(16, 272, 90, 42, "−", tile);
        snprintf(s, sizeof s, "Âm lượng %d%%", a.info.options.volume);
        g.label(240, 293, s);
        button(374, 272, 90, 42, "+", tile);
        return;
    }
    if (a.page == Page::Rest) {
        button(16, 8, 99, 44, "Về", tile);
        g.label(290, 30, "Màn hình nghỉ");
        g.label(240, 88, "Tự bật khi không chạm (phút)");
        for (int i = 0; i < 5; i++) {
            snprintf(s, sizeof s, i ? "%d" : "Tắt", restMinutes[i]);
            button(16 + i * 91, 116, 84, 52, s, i == a.extras.rest ? aqua : tile);
        }
        g.label(240, 200, "Đồng hồ lớn, màn hình tối bớt");
        button(16, 230, 448, 58, "Bật ngay", aqua);
        return;
    }
    if (a.page == Page::Merge) {
        const auto &m = a.merge;
        for (int y = 0; y < games::Merge::rows; y++)
            for (int x = 0; x < games::Merge::cols; x++) {
                int v = m.cell[y][x], px = mergeLeft + x * mergeX, py = mergeTop + y * mergeY;
                // Cool to warm along the app's own accent colours.
                static constexpr unsigned dark[] = {0x1a2b42, 0x2c4a68, 0x2f6277, 0x2f7d80, 0x3a9a8c,
                                                    0x62e3cc, 0xa5e89a, 0xffcf7a, 0xffb26b, 0xff967e},
                                          pale[] = {0xe6edf5, 0xc9dbec, 0xb0d3dd, 0x8fc7c6, 0x4f9f97,
                                                    0x086b61, 0x3f6f2a, 0x95510b, 0xa0441c, 0xad3930};
                int step = std::min(v, 9);
                unsigned fill = (light ? pale : dark)[step];
                g.box(px, py, mergeX - 6, mergeY - 6, 12, fill);
                if (v) {
                    snprintf(s, sizeof s, "%lu", 1ul << v);
                    unsigned text = light ? (step < 4 ? paper : 0xffffff) : step < 5 ? paper : ink;
                    g.label(px + (mergeX - 6) / 2, py + (mergeY - 6) / 2, s, text, fill, v < 10 ? 26 : 18);
                }
            }
        button(366, 8, 106, 44, "Về", tile);
        g.label(419, 78, "Điểm", gold);
        snprintf(s, sizeof s, "%lu", (unsigned long)m.score);
        g.label(419, 102, s);
        g.label(419, 134, "Kỷ lục", gold);
        snprintf(s, sizeof s, "%lu", (unsigned long)std::max(m.score, a.extras.best));
        g.label(419, 158, s);
        if (m.over)
            g.label(419, 190, "Hết nước", red);
        button(366, 212, 106, 44, "Hoàn tác", m.canUndo ? tile : ink);
        button(366, 264, 106, 48, a.sure ? "Bỏ ván?" : "Ván mới", a.sure ? gold : m.over ? aqua : tile);
        return;
    }
    if (a.page == Page::Sudoku) {
        const auto &q = a.sudoku;
        const int pick = q.selected, size = sudokuCell;
        unsigned lines = light ? 0x14273e : 0x9db4cc, near = light ? 0xd3e0ee : 0x1c304b,
                 same = light ? 0xa9d8d1 : 0x2f6277;
        g.box(sudokuLeft - 1, sudokuTop - 1, 9 * size + 2, 9 * size + 2, 0, lines);
        for (int i = 0; i < 81; i++) {
            int r = i / 9, c = i % 9, x = sudokuLeft + c * size, y = sudokuTop + r * size;
            // Thick lines between boxes, thin ones between cells.
            int left = c % 3 ? 1 : 2, top = r % 3 ? 1 : 2;
            bool peer = pick >= 0 && (pick / 9 == r || pick % 9 == c ||
                                      (pick / 27 == r / 3 && pick % 9 / 3 == c / 3));
            unsigned fill = i == pick                                                ? aqua
                            : pick >= 0 && q.value[i] && q.value[i] == q.value[pick] ? same
                            : peer                                                   ? near
                                                                                     : ink;
            g.box(x + left - 1, y + top - 1, size - left, size - top, 0, fill);
            if (!q.value[i])
                continue;
            s[0] = char('0' + q.value[i]), s[1] = 0;
            unsigned color = i == pick ? ink : q.conflict(i) ? red : q.given[i] ? paper : (light ? aqua : gold);
            g.label(x + size / 2, y + size / 2 + 1, s, color, fill, 26);
        }
        button(padLeft, 7, 70, 44, "Về", tile);
        button(padLeft + 76, 7, 72, 44, "Xóa", tile);
        if (q.solved) {
            g.label(padLeft + 74, 110, "Hoàn thành!", aqua);
            g.label(padLeft + 74, 144, "Giỏi lắm", gold);
        } else
            for (int i = 0; i < 9; i++) {
                int x = padLeft + i % 3 * padX, y = padTop + i / 3 * padY;
                g.box(x, y, padX - 4, padY - 4, 10, tile);
                s[0] = char('1' + i), s[1] = 0;
                g.label(x + (padX - 4) / 2, y + (padY - 4) / 2, s, paper, tile, 26);
            }
        static const char *levels[] = {"Mức: Dễ", "Mức: Vừa", "Mức: Khó"};
        button(padLeft, 216, 148, 44, levels[q.level], tile);
        button(padLeft, 268, 148, 45, a.sure ? "Bỏ ván này?" : "Ván mới",
               a.sure ? gold : q.solved ? aqua : tile);
        return;
    }
    if (a.page == Page::Menu) {
        button(16, 8, 99, 44, "Về", tile);
        g.label(230, 30, a.noStorage ? "Lỗi lưu Flash" : "Báo thức và cài đặt",
                a.noStorage ? red : paper);
        button(345, 8, 119, 44, "Cập nhật", a.update.state == Upgrade::Available ? gold : tile);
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
        button(16, 241, 300, 52, "Âm thanh, màn hình, AI", aqua);
        button(328, 241, 136, 52, "Wi-Fi", aqua);
        return;
    }
    char name[256];
    if (a.page == Page::Update) {
        const auto &u = a.update;
        button(16, 8, 99, 44, "Về", u.busy() ? ink : tile);
        g.label(290, 30, "Cập nhật firmware");
        snprintf(s, sizeof s, "Đang chạy v%s", u.running);
        g.label(240, 72, s);
        const char *format = "";
        unsigned color = gold;
        switch (u.state) {
        case Upgrade::Checking:
            format = "Đang kiểm tra bản mới...";
            break;
        case Upgrade::Latest:
            format = "Đang dùng bản mới nhất", color = aqua;
            break;
        case Upgrade::Available:
            format = "Có bản mới v%s";
            break;
        case Upgrade::NoServer:
            format = "Không đọc được máy chủ cập nhật", color = red;
            break;
        case Upgrade::Downloading:
            format = "Đang tải và ghi • %d%%";
            break;
        case Upgrade::Receiving:
            format = "Đang nhận tệp từ điện thoại • %d%%";
            break;
        case Upgrade::Done:
            format = "Xong • Đang khởi động lại", color = aqua;
            break;
        case Upgrade::Failed:
            format = "Ghi không thành công • Bản cũ vẫn chạy", color = red;
            break;
        case Upgrade::BadFile:
            format = "Tệp không phải firmware của mạch này", color = red;
            break;
        default:
            break;
        }
        if (u.state == Upgrade::Available)
            snprintf(s, sizeof s, format, u.latest);
        else if (u.state == Upgrade::Downloading || u.state == Upgrade::Receiving)
            snprintf(s, sizeof s, format, u.percent);
        else
            snprintf(s, sizeof s, "%s", format);
        g.label(240, 104, s, color);
        if (u.state == Upgrade::Downloading || u.state == Upgrade::Receiving) {
            g.box(16, 128, 448, 52, 12, tile);
            if (u.percent)
                g.box(16, 128, std::max(24, 448 * u.percent / 100), 52, 12, aqua);
        } else if (u.state == Upgrade::Available) {
            snprintf(s, sizeof s, "Cài bản v%s", u.latest);
            button(16, 128, 448, 52, s, aqua);
        } else
            button(16, 128, 448, 52, u.busy() ? "Đang kiểm tra..." : "Kiểm tra bản mới", tile);
        if (!a.online)
            g.label(240, 236, "Kết nối Wi-Fi để cập nhật", gold);
        else if (u.address[0]) {
            g.label(240, 214, "Hoặc tải tệp .bin lên từ điện thoại", paper);
            g.label(240, 244, "cùng Wi-Fi, mở trình duyệt vào:", paper);
            g.label(240, 284, u.address, aqua);
        }
        return;
    }
    if (a.page == Page::Wifi) {
        const auto &w = a.wifi;
        button(16, 8, 99, 44, "Về", tile);
        g.label(230, 30, "Wi-Fi 2,4 GHz");
        button(345, 8, 119, 44, w.scanning ? "Đang quét" : "Quét lại", tile);
        const char *format = nullptr, *who = w.current;
        unsigned color = gold;
        switch (w.outcome) {
        case Outcome::Joining:
            format = "Đang kết nối %s...", who = w.target;
            break;
        case Outcome::WrongPassword:
            format = "Sai mật khẩu: %s", who = w.target, color = red;
            break;
        case Outcome::NotFound:
            format = "Không thấy mạng: %s", who = w.target, color = red;
            break;
        case Outcome::Failed:
            format = "Không kết nối được: %s", who = w.target, color = red;
            break;
        default:
            break;
        }
        if (!format) {
            if (!w.current[0])
                format = "Chưa có Wi-Fi • Chọn mạng bên dưới";
            else if (w.link == Link::Connected)
                format = "Đang dùng: %s", color = aqua;
            else
                format = "Đang kết nối: %s";
        }
        g.fit(who, name, sizeof name, 260, false);
        snprintf(s, sizeof s, format, name);
        g.label(240, 72, s, color);
        for (int i = 0; i < wifiRows; i++) {
            int index = w.top + i, y = 90 + 44 * i;
            if (index >= w.count)
                break;
            const auto &n = w.list[index];
            bool active = w.link == Link::Connected && !strcmp(n.ssid, w.current);
            g.box(16, y, 448, 40, 10, active ? aqua : tile);
            unsigned fg = active ? ink : paper, bg = active ? aqua : tile;
            g.fit(n.ssid, name, sizeof name, 320, false);
            g.line(30, y + 20 - 13, name, fg, bg, 18, true);
            if (!n.secure)
                g.label(381, y + 20, "Mở", active ? ink : gold, bg);
            int level = n.rssi > -55 ? 4 : n.rssi > -65 ? 3 : n.rssi > -75 ? 2 : 1;
            for (int b = 0; b < 4; b++)
                g.box(414 + b * 10, y + 30 - 6 * (b + 1), 7, 6 * (b + 1), 0,
                      b < level ? fg : (light ? 0xb8c6d6 : 0x3d5470));
        }
        if (!w.count)
            g.label(240, 178, w.scanning ? "Đang quét mạng..." : "Không thấy mạng 2,4 GHz nào", paper);
        button(16, 270, 90, 42, "▲", w.top > 0 ? tile : ink);
        button(116, 270, 90, 42, "▼", w.top + wifiRows < w.count ? tile : ink);
        button(216, 270, 248, 42, "Nhập mạng ẩn", tile);
        return;
    }
    if (a.page == Page::Keys) {
        const auto &e = a.entry;
        button(5, 6, 80, 42, "Hủy", tile);
        g.box(92, 6, 296, 42, 10, tile);
        size_t n = strlen(e.text);
        char shown[64 * 3 + 1] = {};
        if (e.hide && !e.naming)
            for (size_t i = 0; i < n; i++)
                strcat(shown, "•");
        else
            memcpy(shown, e.text, n + 1);
        g.fit(shown, name, sizeof name, 272, true);
        int pen = g.line(102, 27 - 13, name, paper, tile, 18, true);
        g.box(103 + pen, 14, 2, 26, 0, aqua); // cursor
        button(396, 6, 79, 42, e.hide ? "Hiện" : "Ẩn", tile);
        if (e.invalid)
            snprintf(s, sizeof s, "%s", e.naming ? "Nhập tên mạng trước" : "Mật khẩu cần 8–63 ký tự");
        else if (e.naming)
            snprintf(s, sizeof s, "Tên mạng ẩn • %d ký tự", int(n));
        else {
            g.fit(e.ssid, name, sizeof name, 260, false);
            snprintf(s, sizeof s, "%s • %d ký tự", name, int(n));
        }
        g.label(240, 66, s, e.invalid ? red : gold);
        for (int r = 0; r < 3; r++)
            for (int c = 0; c < 10; c++) {
                int x = keyLeft + c * keyPitch, y = keyTop + r * keyStep;
                char text[4] = {keyChar(e.layer, r * 10 + c), 0};
                const char *cap = text;
                unsigned fill = tile;
                if (r == 2 && c == 0) {
                    cap = e.layer < 2 ? "↑" : e.layer == 2 ? "#+=" : "123";
                    fill = e.layer == 1 || e.layer == 3 ? aqua : tile;
                } else if (r == 2 && c == 9)
                    cap = "←";
                button(x, y, keyWidth, keyHeight, cap, fill);
            }
        int y = keyTop + 3 * keyStep;
        button(5, y, 90, keyHeight, e.layer < 2 ? "123" : "ABC", tile);
        button(99, y, 231, keyHeight, "Dấu cách", tile);
        button(334, y, 141, keyHeight, e.naming ? "Tiếp" : "Kết nối", aqua);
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
        g.label(240, 28, "Âm thanh, màn hình, AI");
        for (int j = 0; j <= 1; j++) {
            int y = 52 + j * 48;
            g.line(18, y + 9, j ? "Độ sáng" : "Âm lượng", paper, ink, 18, true);
            button(245, y, 59, 44, "−", tile);
            button(405, y, 59, 44, "+", tile);
            snprintf(s, sizeof s, "%d%%", j ? a.choices.brightness : a.choices.volume);
            g.label(354, y + 22, s, a.choices.volume || j ? paper : red);
        }
        g.line(18, 157, "Giao diện", paper, ink, 18, true);
        button(245, 148, 219, 44, light ? "Sáng" : "Tối", tile);
        g.line(18, 205, "Trợ lý AI", paper, ink, 18, true);
        button(245, 196, 219, 44, a.choices.protocol ? "Custom (API riêng)" : "Xiaozhi", tile);
        foot();
        return;
    }
    auto t = a.now;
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
    else if (a.xiaozhi() && a.talk.status == Assistant::NeedCode && a.talk.code[0]) {
        snprintf(s, sizeof s, "Mã kích hoạt %s • Nhập ở xiaozhi.me", a.talk.code);
        g.label(240, 146, s, gold);
    }
    else if (a.pending)
        g.label(240, 146, "Chờ giờ từ Wi-Fi hoặc USB để khôi phục", gold);
    else if (a.localOnly)
        g.label(240, 146, "Chưa có giờ • Hẹn chỉ chạy khi có điện", gold);
    else if (a.clockReady) {
        auto date = lunar(t.tm_year + 1900, t.tm_mon + 1, t.tm_mday);
        snprintf(s, sizeof s, "Âm lịch   %02d / %02d%s / %d", date.day, date.month,
                 date.leap ? " nhuận" : "", date.year);
        g.label(240, 146, s, gold);
    } else if (!a.wifi.current[0])
        g.label(240, 146, "Chưa có Wi-Fi • Vào Cài đặt → Wi-Fi", gold);
    else if (a.online)
        g.label(240, 146, "Đã có Wi-Fi • Đang lấy giờ từ Internet", gold);
    else
        g.label(240, 146, "Đang kết nối Wi-Fi...", gold);
    if (a.chatting()) {
        // Covers the date line and timer row until the answer ends.
        g.box(16, 128, 448, 108, 12, tile);
        snprintf(s, sizeof s, "Bạn: %s", a.talk.heard[0] ? a.talk.heard : "...");
        g.fit(s, name, sizeof name, 420, false);
        g.line(30, 136, name, gold, tile, 18, true);
        g.wrap(30, 166, 420, a.talk.reply, 2, paper, tile);
    } else if (a.seconds || a.pending) {
        g.box(16, 179, 196, 54, 12, tile);
        if (a.pending)
            snprintf(s, sizeof s, "Chờ đồng bộ");
        else
            snprintf(s, sizeof s, "Còn  %02d:%02d", a.seconds / 60, a.seconds % 60);
        g.label(114, 206, s, paper, tile);
        button(220, 179, 116, 54, "Hủy hẹn", gold);
    } else {
        button(16, 179, 52, 54, "−", tile);
        button(164, 179, 48, 54, "+", tile);
        snprintf(s, sizeof s, "%d phút", a.minutes);
        g.label(116, 206, s);
        button(220, 179, 116, 54, "Hẹn giờ", tile);
    }
    if (!a.chatting())
        button(345, 179, 119, 54, "Tiện ích", a.tuned >= 0 ? gold : aqua);
    static const char *state[] = {"Giữ để hỏi AI", "Đang nghe • Thả để gửi",    "Đang xử lý...",
                                  "Đang trả lời",  "Lỗi kết nối hoặc âm thanh", "Giữ lâu hơn để hỏi",
                                  "Chưa có Wi-Fi", "Cài API qua USB",           "Kiểm tra mic và loa"};
    const char *caption = state[int(a.voice)];
    if (a.xiaozhi() && a.voice == Voice::Setup)
        caption = "Cần kích hoạt Xiaozhi";
    if (a.xiaozhi() && a.voice == Voice::Idle && a.talk.status == Assistant::NeedCode)
        caption = "Nhập mã trên xiaozhi.me";
    if (a.echo && a.voice == Voice::Idle)
        caption = "Giữ để thử mic và loa";
    if (a.echo && a.voice == Voice::Listening)
        caption = "Thả để nghe lại";
    if (a.echo && a.voice == Voice::Playing)
        caption = "Đang phát lại";
    button(16, 248, 317, 58, caption, a.voice == Voice::Listening ? gold : aqua);
    button(345, 248, 119, 58, "Cài đặt", tile);
}
