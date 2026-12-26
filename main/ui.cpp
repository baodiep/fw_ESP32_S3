#include "ui.h"
#include <cmath>
#include <cstdio>
#include <cstring>

namespace {
using namespace desk;
// Private-use characters made by tools/font.py, in the same order.
enum Icon : unsigned {
    IconTalk = 0xE000, IconAlarm, IconRadio, IconGear, IconTimer, IconCalendar, IconMerge, IconShikaku,
    IconWifi, IconMoon, IconUpdate, IconInfo, IconSun, IconVolume, IconTurn, IconTheme, IconPlay, IconStop,
    IconBack, IconForward, IconScreen, IconCloud, IconPartly, IconFog, IconRain, IconStorm, IconMoney, IconCalc
};
inline uint16_t pack(unsigned c) {
    return __builtin_bswap16(uint16_t(((c >> 8) & 0xf800) | ((c >> 5) & 0x7e0) | ((c >> 3) & 31)));
}
// a: 0 keeps the pixel, 256 replaces it.
inline uint16_t blend(uint16_t under, unsigned c, unsigned a) {
    unsigned u = __builtin_bswap16(under), v = __builtin_bswap16(pack(c)), k = a >> 3;
    unsigned u2 = (u | (u << 16)) & 0x07e0f81f, v2 = (v | (v << 16)) & 0x07e0f81f;
    unsigned m = ((u2 * (32 - k) + v2 * k) >> 5) & 0x07e0f81f;
    return __builtin_bswap16(uint16_t(m | (m >> 16)));
}
inline unsigned mix(unsigned a, unsigned b, int k) { // k of 256 parts of b
    unsigned out = 0;
    for (int s = 0; s < 24; s += 8)
        out |= ((((a >> s) & 255) * (256 - k) + ((b >> s) & 255) * k) >> 8) << s;
    return out;
}
// Glyph positions sorted by size and character, built on first use.
struct Index {
    const unsigned char *font = nullptr;
    int count = 0;
    struct Entry {
        uint32_t key, at;
    } entry[900];
    void build(const unsigned char *data, size_t length) {
        if (font == data)
            return;
        font = data, count = 0;
        for (size_t at = 0; at + 6 <= length && count < 900;) {
            auto p = data + at;
            size_t size = 6 + p[4] * p[5] / 2;
            if (at + size > length)
                break;
            entry[count++] = {uint32_t(p[2] << 16 | p[1] << 8 | p[0]), uint32_t(at)};
            at += size;
        }
        std::sort(entry, entry + count, [](const Entry &a, const Entry &b) { return a.key < b.key; });
    }
    const unsigned char *find(unsigned c, int size) const {
        uint32_t key = uint32_t(size) << 16 | c;
        auto it = std::lower_bound(entry, entry + count, key, [](const Entry &e, uint32_t k) { return e.key < k; });
        return c <= 0xffff && it != entry + count && it->key == key ? font + it->at : nullptr;
    }
};
Index fontIndex;

struct Canvas {
    uint16_t *pixels;
    int W, H;
    int clipped = 0;
    void row(int x, int y, int w, unsigned c, unsigned alpha) {
        if (y < 0 || y >= H)
            return;
        int end = std::min(W, x + w);
        x = std::max(0, x);
        auto p = pixels + W * y;
        if (alpha >= 256) {
            uint16_t v = pack(c);
            for (; x < end; ++x)
                p[x] = v;
        } else
            for (; x < end; ++x)
                p[x] = blend(p[x], c, alpha);
    }
    void dot(int x, int y, unsigned c, unsigned alpha) {
        if (x >= 0 && x < W && y >= 0 && y < H)
            pixels[W * y + x] = blend(pixels[W * y + x], c, alpha);
    }
    // A rounded box with smooth corners, shaded from `top` to `bottom`.
    void box(int x, int y, int w, int h, int r, unsigned top, unsigned bottom, unsigned alpha = 256) {
        r = std::min(r, std::min(w, h) / 2);
        for (int j = 0; j < h; ++j) {
            unsigned c = top == bottom ? top : mix(top, bottom, j * 256 / h);
            int edge = std::min(j, h - 1 - j);
            if (edge >= r) {
                row(x, y + j, w, c, alpha);
                continue;
            }
            float dy = r - edge - .5f;
            int solid = r; // first fully covered column
            for (int i = 0; i < r; ++i) {
                float dx = r - i - .5f, cover = r - std::sqrt(dx * dx + dy * dy) + .5f;
                if (cover >= 1) {
                    solid = i;
                    break;
                }
                if (cover > 0) {
                    unsigned a = unsigned(cover * alpha);
                    dot(x + i, y + j, c, a);
                    dot(x + w - 1 - i, y + j, c, a);
                }
            }
            row(x + solid, y + j, w - 2 * solid, c, alpha);
        }
    }
    static unsigned decode(const char *&s) {
        unsigned c = (uint8_t)*s++;
        if (c >= 192) {
            int n = c >= 240 ? 3 : c >= 224 ? 2 : 1;
            c &= n == 3 ? 7 : n == 2 ? 15 : 31;
            while (n-- && (*s & 0xc0) == 0x80)
                c = c * 64 + (*s++ & 63);
        }
        return c;
    }
    void glyph(int x, int y, const unsigned char *p, unsigned color) {
        int w = p[4], h = p[5];
        p += 6;
        for (int j = 0; j < h; ++j)
            for (int i = 0; i < w; i += 2, ++p) {
                if (!*p)
                    continue;
                for (int k = 0; k < 2; k++)
                    if (unsigned a = k ? *p & 15 : *p >> 4)
                        dot(x + i + k, y + j, color, a * 256 / 15);
            }
    }
    int line(int x, int y, const char *s, unsigned color, int size, bool print) {
        int pen = 0;
        while (*s) {
            unsigned c = decode(s);
            // Network names may hold characters the packed font lacks.
            auto p = fontIndex.find(c, size);
            if (!p)
                p = fontIndex.find('?', size);
            if (!p)
                continue;
            if (print)
                glyph(x + pen, y, p, color);
            pen += p[3];
        }
        return pen;
    }
    int measure(const char *s, int size) { return line(0, 0, s, 0, size, false); }
    // Copies `s` into `out`, cut to `width` pixels. `tail` keeps the end,
    // as in a text field, otherwise the start is kept.
    void fit(const char *s, char *out, size_t cap, int width, bool tail, int size = 18) {
        snprintf(out, cap, "%s", s);
        if (measure(out, size) <= width)
            return;
        const char *dots = "…";
        int room = width - measure(dots, size);
        if (tail) {
            const char *p = s;
            while (*p && measure(p, size) > room)
                decode(p);
            snprintf(out, cap, "%s%s", dots, p);
        } else {
            size_t n = strlen(out);
            while (n) {
                out[n] = 0;
                if (measure(out, size) <= room)
                    break;
                // Step back over a whole UTF-8 sequence.
                do
                    n--;
                while (n && (out[n] & 0xc0) == 0x80);
            }
            snprintf(out + strlen(out), cap - strlen(out), "%s", dots);
        }
    }
};

struct Colors {
    unsigned back, card, key, text, dim, accent, on, gold, red, line;
};
constexpr Colors dark{0x0c1424, 0x18243a, 0x2a3a56, 0xf3f7fa, 0x9fb0c6, 0x5fe0c8, 0x0c1424, 0xffcf7a, 0xff8f7d, 0x31435f},
    pale{0xeef2f8, 0xffffff, 0xd9e3ef, 0x14273e, 0x5a6b80, 0x0a7568, 0xffffff, 0x95510b, 0xb03a30, 0xc3cfde};

struct App {
    Page page;
    const char *name;
    Icon icon;
    unsigned top, bottom;
};
constexpr App dock[] = {{Page::Talk, "Trợ lý", IconTalk, 0x8b7bf5, 0x5a45d6},
                        {Page::Alarms, "Báo thức", IconAlarm, 0xffb057, 0xe5722b},
                        {Page::Radio, "Radio", IconRadio, 0xf56f8f, 0xc93a68},
                        {Page::Settings, "Cài đặt", IconGear, 0x8495ab, 0x52647d}};
constexpr App grid[] = {{Page::Weather, "Thời tiết", IconPartly, 0x59b4f5, 0x2a74cf},
                        {Page::Money, "Tỷ giá", IconMoney, 0x58c98d, 0x23875a},
                        {Page::Calc, "Máy tính", IconCalc, 0x8c98ad, 0x4d5a72},
                        {Page::Timer, "Hẹn giờ", IconTimer, 0x3fc7b4, 0x178a86},
                        {Page::Calendar, "Lịch", IconCalendar, 0xf2716a, 0xc23f4a},
                        {Page::Merge, "2048", IconMerge, 0xf5b84a, 0xd08a1a},
                        {Page::Shikaku, "Shikaku", IconShikaku, 0x5aa0f2, 0x2f6acb},
                        {Page::Wifi, "Wi-Fi", IconWifi, 0x48b7ea, 0x1c7fbd},
                        {Page::Rest, "Màn nghỉ", IconMoon, 0x6070c8, 0x37418f},
                        {Page::Update, "Cập nhật", IconUpdate, 0x67c47a, 0x338f54}};
constexpr int gridCount = sizeof grid / sizeof *grid;
constexpr const char *dayNames[] = {"Chủ nhật", "Thứ hai", "Thứ ba", "Thứ tư", "Thứ năm", "Thứ sáu", "Thứ bảy"};
constexpr const char *dayShort[] = {"T2", "T3", "T4", "T5", "T6", "T7", "CN"};

struct Ui {
    const Screen &a;
    Canvas *g; // null when only the touch areas are wanted
    const uint16_t *wall;
    void (*visit)(const Zone &, void *);
    void *context;
    const int W = a.width(), H = a.height();
    const bool tall = a.portrait(), light = a.info.options.light;
    const Colors &c = light ? pale : dark;
    char s[320]{};

    // Touch
    void zone(int x, int y, int w, int h, Key key) {
        if (visit)
            visit({key, x, y, w, h}, context);
    }
    // Drawing
    void box(int x, int y, int w, int h, int r, unsigned color, unsigned alpha = 256) {
        if (g)
            g->box(x, y, w, h, r, color, color, alpha);
    }
    int width(const char *t, int size) { return g ? g->measure(t, size) : 0; }
    void check(int x, int w) {
        if (x < 2 || x + w > W - 2)
            g->clipped++;
    }
    void left(int x, int cy, const char *t, unsigned color, int size = 18) {
        if (!g)
            return;
        check(x, g->measure(t, size));
        g->line(x, cy - (size * 2 / 3 + 1), t, color, size, true);
    }
    void label(int cx, int cy, const char *t, unsigned color, int size = 18) {
        left(cx - width(t, size) / 2, cy, t, color, size);
    }
    void right(int x, int cy, const char *t, unsigned color, int size = 18) {
        left(x - width(t, size), cy, t, color, size);
    }
    // Text over the wallpaper, with a soft shadow.
    void bright(int cx, int cy, const char *t, unsigned color = 0xffffff, int size = 18) {
        if (!g)
            return;
        int x = cx - width(t, size) / 2, y = cy - (size * 2 / 3 + 1);
        check(x, width(t, size));
        const int d = size > 40 ? 2 : 1;
        g->line(x + d, y + d, t, mix(0x0a1220, color, 40), size, true);
        g->line(x, y, t, color, size, true);
    }
    // Centred, word-wrapped text of up to `lines` lines from the line centred
    // on `cy`. Returns the number of lines used; the last one ends in "…" when
    // the text is longer.
    int para(int x, int cy, int room, const char *t, int lines, unsigned color, int size = 18, bool centre = true) {
        if (!g)
            return 0;
        const int step = size + 8;
        char row[320];
        int n = 0;
        while (n < lines) {
            while (*t == ' ')
                ++t;
            if (!*t)
                break;
            const char *end = nullptr;
            for (const char *q = t;;) {
                while (*q == ' ')
                    ++q;
                while (*q && *q != ' ')
                    ++q;
                size_t bytes = q - t;
                if (bytes >= sizeof row)
                    break;
                memcpy(row, t, bytes);
                row[bytes] = 0;
                if (g->measure(row, size) > room)
                    break;
                end = q;
                if (!*q)
                    break;
            }
            bool last = !end || (n == lines - 1 && *end);
            if (last)
                g->fit(t, row, sizeof row, room, false, size);
            else {
                memcpy(row, t, end - t);
                row[end - t] = 0;
            }
            if (centre)
                label(x + room / 2, cy + n * step, row, color, size);
            else
                left(x, cy + n * step, row, color, size);
            ++n;
            if (last)
                break;
            t = end;
        }
        return n;
    }
    void glyph(int cx, int cy, unsigned icon, unsigned color, int size = 22) {
        if (g)
            if (auto p = fontIndex.find(icon, size))
                g->glyph(cx - p[4] / 2, cy - p[5] / 2, p, color);
    }
    unsigned lit(Key key, unsigned fill) const {
        return key != Key::None && key == a.pressed ? mix(fill, light ? 0x000000 : 0xffffff, 48) : fill;
    }
    // A caption centred in `w` pixels, in the small size when it is too long.
    void caption(int cx, int cy, int w, const char *t, unsigned color) {
        if (!g)
            return;
        int size = width(t, 18) > w ? 13 : 18;
        if (width(t, size) > w)
            g->clipped++;
        label(cx, cy, t, color, size);
    }
    void button(int x, int y, int w, int h, Key key, const char *t, unsigned fill) {
        zone(x, y, w, h, key);
        box(x, y, w, h, std::min(14, h / 2), lit(key, fill));
        caption(x + w / 2, y + h / 2, w - 8, t, fill == c.accent || fill == c.gold ? c.on : c.text);
    }
    void round(int cx, int cy, int size, Key key, unsigned icon, unsigned fill) {
        zone(cx - size / 2, cy - size / 2, size, size, key);
        box(cx - size / 2, cy - size / 2, size, size, size / 2, lit(key, fill));
        glyph(cx, cy, icon, fill == c.accent ? c.on : c.text);
    }
    void slider(int x, int y, int w, int h, Key key, unsigned icon, int percent) {
        zone(x, y, w, h, key);
        if (!g)
            return;
        box(x, y, w, h, 14, c.key);
        // The filled part keeps its rounded end inside the track.
        int full = std::max(h, w * percent / 100);
        box(x, y, full, h, 14, c.accent);
        glyph(x + h / 2, y + h / 2, icon, c.on);
        snprintf(s, sizeof s, "%d%%", percent);
        right(x + w - 12, y + h / 2, s, full > w - 14 ? c.on : c.text, 13);
    }
    void toggle(int x, int y, bool on) {
        box(x, y, 50, 28, 14, on ? c.accent : c.key);
        box(x + (on ? 25 : 3), y + 3, 22, 22, 11, on ? c.on : c.dim);
    }
    void bars(int x, int y, int level, unsigned color, unsigned rest) {
        for (int b = 0; b < 4; b++)
            box(x + b * 5, y - 3 * (b + 1), 3, 3 * (b + 1), 1, b < level ? color : rest);
    }
    static int strength(int rssi) { return rssi > -55 ? 4 : rssi > -65 ? 3 : rssi > -75 ? 2 : 1; }
    void clockText(int minute) { snprintf(s, sizeof s, "%02d:%02d", minute / 60 % 100, minute % 60); }

    void status(bool overWall) {
        if (!g)
            return;
        unsigned color = overWall ? 0xffffff : c.text, faint = overWall ? 0x8fa3bd : c.line;
        if (a.clockReady)
            clockText(a.now.tm_hour * 60 + a.now.tm_min);
        else
            snprintf(s, sizeof s, "--:--");
        left(12, 13, s, color, 13);
        int x = W - 32;
        int level = 0;
        for (int i = 0; i < a.wifi.count; i++)
            if (!strcmp(a.wifi.list[i].ssid, a.wifi.current))
                level = strength(a.wifi.list[i].rssi);
        bars(x, 19, a.online ? (level ? level : 4) : 0, color, faint);
        auto flag = [&](const char *t, unsigned tint) {
            x -= width(t, 13) + 10;
            left(x, 13, t, tint, 13);
        };
        if (!a.online)
            flag("Mất mạng", overWall ? 0xffcf7a : c.gold);
        if (a.seconds) {
            snprintf(s, sizeof s, "Hẹn %d:%02d", a.seconds / 60, a.seconds % 60);
            flag(s, color);
        }
        if (a.tuned >= 0)
            flag("Radio", color);
    }
    void handle(bool overWall = false) {
        box(W / 2 - 50, H - 8, 100, 4, 2, overWall ? 0xffffff : c.dim, 200);
    }
    // Plain page: status bar, Back, title and at most one action on the right.
    void frame(const char *title, Key action = Key::None, const char *word = "", bool strong = false) {
        char kept[48];
        snprintf(kept, sizeof kept, "%s", title); // may be in `s`, which status() reuses
        box(0, 0, W, H, 0, c.back);
        status(false);
        zone(0, 24, 58, 48, Key::Back);
        box(10, 29, 36, 36, 18, lit(Key::Back, c.card));
        glyph(27, 47, IconBack, c.text);
        left(58, 47, kept, c.text);
        if (g && action != Key::None && 58 + width(kept, 18) > W - 122)
            g->clipped++;
        if (action != Key::None)
            button(W - 118, 29, 108, 36, action, word, strong ? c.accent : c.card);
        handle();
    }

    // Short messages in order of urgency, for the clock page and the centre.
    struct Note {
        char text[96];
        unsigned color;
    };
    int notes(Note *out, int most) {
        int n = 0;
        const unsigned plain = 0xffffff, warm = 0xffcf7a, bad = 0xff9d8c, good = 0x7ff0da;
        auto add = [&](unsigned color, const char *format, auto... args) {
            if (n < most) {
                snprintf(out[n].text, sizeof out[n].text, format, args...);
                out[n++].color = color;
            }
        };
        if (a.noStorage)
            add(bad, "%s", "Lỗi Flash • Chưa lưu được");
        if (a.xiaozhi() && a.talk.status == Assistant::NeedCode && a.talk.code[0])
            add(warm, "Mã kích hoạt AI: %s", a.talk.code);
        if (a.pending)
            add(warm, "%s", "Chờ có giờ để khôi phục hẹn");
        else if (a.localOnly)
            add(warm, "%s", "Hẹn chỉ chạy khi có điện");
        if (!a.clockReady)
            add(warm, "%s", !a.wifi.current[0] ? "Chưa có Wi-Fi • Mở app Wi-Fi"
                            : a.online         ? "Đang lấy giờ từ Internet"
                                               : "Đang kết nối Wi-Fi...");
        if (a.seconds)
            add(good, "Hẹn giờ còn %02d:%02d", a.seconds / 60, a.seconds % 60);
        if (a.tuned >= 0)
            add(good, a.radio.state == Tune::Playing ? "Đang phát %s" : "Đang mở %s", stations[a.tuned].name);
        if (a.update.state == Upgrade::Available)
            add(warm, "Có bản mới v%s", a.update.latest);
        if (a.nextAlarm) {
            auto t = a.nextAlarm + zone_;
            int m = int(t % day / 60), w = int((t / day + 3) % 7);
            add(plain, "Báo thức %02d:%02d %s", m / 60, m % 60, dayShort[w]);
        }
        return n;
    }
    static constexpr int64_t zone_ = desk::zone;

    void icon(int x, int y, int w, int h, const App &app, bool named) {
        Key key = launch(app.page);
        zone(x, y, w, h, key);
        if (!g)
            return;
        int tx = x + (w - tileSize) / 2, ty = y + 2;
        g->box(tx, ty, tileSize, tileSize, 15, lit(key, app.top), lit(key, app.bottom));
        glyph(tx + tileSize / 2, ty + tileSize / 2, app.icon, 0xffffff, 34);
        if (app.page == Page::Update && a.update.state == Upgrade::Available)
            box(tx + tileSize - 12, ty - 3, 15, 15, 8, 0xff5a4d);
        if (named)
            bright(x + w / 2, ty + tileSize + 13, app.name, 0xffffff, 13);
    }
    void home() {
        if (g)
            memcpy(g->pixels, wall, W * H * 2);
        status(true);
        const auto &t = a.now;
        const int dockY = H - 78;
        if (a.home == 0) {
            const int y = tall ? 124 : 84;
            if (a.clockReady) {
                clockText(t.tm_hour * 60 + t.tm_min);
                bright(W / 2, y, s, 0xffffff, 76);
                snprintf(s, sizeof s, "%s, %02d/%02d/%04d", dayNames[t.tm_wday], t.tm_mday, t.tm_mon + 1,
                         t.tm_year + 1900);
                bright(W / 2, y + 60, s);
                auto date = lunar(t.tm_year + 1900, t.tm_mon + 1, t.tm_mday);
                snprintf(s, sizeof s, "Âm lịch %02d/%02d%s/%d", date.day, date.month, date.leap ? " nhuận" : "",
                         date.year);
                bright(W / 2, y + 88, s, 0xffdf9e);
            } else
                bright(W / 2, y, "--:--", 0xffffff, 76);
            Note list[4];
            int n = g ? notes(list, tall ? 4 : 1) : 0;
            if (tall && n) {
                box(20, 246, W - 40, 16 + n * 26, 16, 0x0a1220, 110);
                for (int i = 0; i < n; i++)
                    label(W / 2, 267 + i * 26, list[i].text, list[i].color);
            } else if (n)
                bright(W / 2, 208, list[0].text, list[0].color);
        } else {
            const int cols = tall ? 3 : 5, cw = (W - 16) / cols, ch = tall ? 87 : 94;
            for (int i = 0; i < gridCount; i++)
                icon(8 + i % cols * cw, (tall ? 38 : 36) + i / cols * ch, cw, 78, grid[i], true);
        }
        for (int i = 0; i < homePages; i++)
            box(W / 2 - homePages * 7 + i * 14 + 3, dockY - 11, 7, 7, 4, 0xffffff, i == a.home ? 256 : 96);
        const int dw = tall ? W - 24 : 340, dx = (W - dw) / 2;
        box(dx, dockY, dw, 68, 20, 0xffffff, 48);
        for (int i = 0; i < 4; i++)
            icon(dx + 4 + i * (dw - 8) / 4, dockY + 5, (dw - 8) / 4, 60, dock[i], false);
    }
    void sheet() {
        if (g) {
            memcpy(g->pixels, wall, W * H * 2);
            g->box(0, 0, W, H, 0, 0x0a1220, 0x0a1220, 176);
        }
        const Colors &c = this->c;
        const int left_ = 16, w = tall ? W - 32 : 224, tw = (w - 16) / 3;
        if (a.clockReady) {
            clockText(a.now.tm_hour * 60 + a.now.tm_min);
            left(left_, 19, s, 0xffffff);
            snprintf(s, sizeof s, "%s, %02d/%02d", dayNames[a.now.tm_wday], a.now.tm_mday, a.now.tm_mon + 1);
            right(W - 16, 19, s, 0xffffff, 13);
        }
        auto tile = [&](int i, Key key, unsigned icon, const char *name, bool on) {
            int x = left_ + i % 3 * (tw + 8), y = 38 + i / 3 * 70;
            zone(x, y, tw, 62, key);
            box(x, y, tw, 62, 16, lit(key, on ? c.accent : c.card), on ? 256 : 224);
            glyph(x + tw / 2, y + 21, icon, on ? c.on : c.text);
            label(x + tw / 2, y + 48, name, on ? c.on : c.text, 13);
        };
        tile(0, launch(Page::Wifi), IconWifi, "Wi-Fi", a.online);
        tile(1, Key::Tune, a.tuned >= 0 ? IconStop : IconPlay, "Radio", a.tuned >= 0);
        tile(2, Key::Turn, IconTurn, "Xoay", false);
        tile(3, Key::Theme, IconTheme, light ? "Sáng" : "Tối", light);
        tile(4, Key::RestNow, IconMoon, "Nghỉ", false);
        tile(5, launch(Page::Settings), IconGear, "Cài đặt", false);
        slider(left_, 182, w, 48, Key::Light, IconSun, a.info.options.brightness);
        slider(left_, 240, w, 48, Key::Volume, IconVolume, a.info.options.volume);
        if (g) {
            Note list[5];
            int n = notes(list, tall ? 4 : 5), x = tall ? 16 : 256, y = tall ? 306 : 38, room = W - x - 16;
            left(x, y + 10, "Thông báo", 0xffffff);
            if (!n)
                left(x, y + 42, "Không có thông báo", 0xb8c6d6, 13);
            for (int i = 0; i < n; i++) {
                box(x, y + 28 + i * 36, room, 32, 10, 0xffffff, 32);
                char cut[128];
                g->fit(list[i].text, cut, sizeof cut, room - 20, false, 13);
                left(x + 10, y + 44 + i * 36, cut, list[i].color, 13);
            }
        }
        handle(true);
    }
    void talk() {
        frame("Trợ lý AI", launch(Page::Api), a.xiaozhi() ? "Xiaozhi" : "Custom");
        const int by = H - 88, top = 76, room = W - 56;
        box(12, top, W - 24, by - top - 12, 16, c.card);
        const bool code = a.xiaozhi() && a.talk.status == Assistant::NeedCode && a.talk.code[0];
        if (code) {
            label(W / 2, top + 26, "Mã kích hoạt", c.text);
            label(W / 2, top + 60, a.talk.code, c.gold, 26);
            para(28, top + 96, room, "Vào xiaozhi.me, chọn Thêm thiết bị rồi nhập mã này.", 3, c.dim, 13);
        } else if (a.talk.heard[0] || a.talk.reply[0]) {
            const char *heard = a.talk.heard[0] ? a.talk.heard : "...";
            const int lines = (by - top - 40) / 26;
            // A long answer is set smaller, under one line of the question.
            if (width(a.talk.reply, 18) > (lines - 1) * room * 9 / 10) {
                para(28, top + 18, room, heard, 1, c.gold, 13, false);
                para(28, top + 42, room, a.talk.reply, (by - top - 50) / 21, c.text, 13, false);
            } else {
                int n = para(28, top + 22, room, heard, 2, c.gold, 18, false);
                para(28, top + 28 + n * 26, room, a.talk.reply, lines - n, c.text, 18, false);
            }
        } else {
            const char *hint = a.echo      ? "Chưa có API. Chạm Custom ở trên để điền URL và key, hoặc giữ nút để thử mic và loa."
                               : !a.online ? "Cần Wi-Fi để trò chuyện."
                                           : "Giữ nút bên dưới, nói câu hỏi rồi thả tay. Giữ nút BOOT trên mạch cũng được.";
            glyph(W / 2, top + 32, IconTalk, c.accent, 34);
            para(28, top + 74, room, hint, 4, c.dim);
        }
        static const char *state[] = {"Giữ để hỏi AI", "Đang nghe • Thả để gửi", "Đang xử lý...",
                                      "Đang trả lời", "Lỗi kết nối hoặc âm thanh", "Giữ lâu hơn để hỏi",
                                      "Chưa có Wi-Fi", "Cần cài API", "Kiểm tra mic và loa"};
        const char *word = state[int(a.voice)];
        if (a.xiaozhi() && a.voice == Voice::Setup)
            word = "Cần kích hoạt Xiaozhi";
        if (a.echo && a.voice == Voice::Idle)
            word = "Giữ để thử mic và loa";
        if (a.echo && a.voice == Voice::Listening)
            word = "Thả để nghe lại";
        if (a.echo && a.voice == Voice::Playing)
            word = "Đang phát lại";
        const int fresh = !a.xiaozhi() && a.talk.turns ? 116 : 0;
        if (fresh) {
            button(W - 12 - fresh + 8, by, fresh - 8, 68, Key::Forget, "", c.card);
            label(W - 8 - fresh / 2, by + 24, "Chat mới", c.text, 13);
            snprintf(s, sizeof s, "Nhớ %d lượt", a.talk.turns);
            label(W - 8 - fresh / 2, by + 46, s, c.dim, 13);
        }
        button(12, by, W - 24 - fresh, 68, Key::Ask, word, a.voice == Voice::Listening ? c.gold : c.accent);
    }
    void timer() {
        frame("Hẹn giờ");
        const int y = tall ? 150 : 118;
        const bool running = a.seconds || a.pending || a.info.deadline;
        int left = running ? a.seconds : a.minutes * 60;
        if (left >= 6000)
            snprintf(s, sizeof s, "%d:%02d", left / 60, left % 60);
        else
            snprintf(s, sizeof s, "%02d:%02d", left / 60, left % 60);
        if (a.pending)
            label(W / 2, y, "Chờ đồng bộ giờ", c.gold);
        else
            label(W / 2, y, s, running ? c.accent : c.text, 76);
        if (running) {
            para(16, y + (tall ? 80 : 60), W - 32,
                 a.localOnly ? "Chưa có giờ • Hẹn chỉ chạy khi có điện" : "Tắt nguồn rồi bật lại, hẹn vẫn chạy tiếp", 2,
                 c.dim, 13);
        } else {
            const int by = tall ? 218 : 168;
            for (int i = 0; i < 5; i++) {
                int pitch = (W - 24 + 8) / 5;
                snprintf(s, sizeof s, tall ? "%d" : "%d phút", presetMinutes[i]);
                button(12 + i * pitch, by, pitch - 8, 48, plus(Key::Preset0, i), s,
                       a.minutes == presetMinutes[i] ? c.key : c.card);
            }
            if (tall) {
                label(W / 2, by - 14, "Chọn nhanh số phút", c.dim, 13);
                button(12, 286, 144, 62, Key::Minus, "− 1 phút", c.card);
                button(164, 286, 144, 62, Key::Plus, "+ 1 phút", c.card);
            } else {
                button(12, 84, 64, 68, Key::Minus, "−", c.card);
                button(W - 76, 84, 64, 68, Key::Plus, "+", c.card);
            }
        }
        button(12, H - 84, W - 24, 62, Key::Start, running ? "Hủy hẹn" : "Bắt đầu", running ? c.gold : c.accent);
    }
    void alarms() {
        frame("Báo thức");
        for (int i = 0; i < int(slots); i++) {
            const auto &m = a.info.alarms[i];
            const int h = tall ? 92 : 68, y = 76 + i * (h + 8), x = 12, w = W - 24;
            zone(x, y, w - 82, h, plus(Key::Edit0, i));
            zone(x + w - 82, y, 82, h, plus(Key::Switch0, i));
            if (!g)
                continue;
            box(x, y, w, h, 16, lit(plus(Key::Edit0, i), c.card));
            clockText(m.minute);
            left(x + 18, y + h / 2 - 12, s, m.enabled ? c.text : c.dim, 26);
            if (m.days == 127)
                snprintf(s, sizeof s, "Mỗi ngày");
            else if (m.days == 31)
                snprintf(s, sizeof s, "Thứ hai đến thứ sáu");
            else {
                s[0] = 0;
                for (int j = 0; j < 7; j++)
                    if (m.days & (1 << j))
                        snprintf(s + strlen(s), sizeof s - strlen(s), "%s%s", s[0] ? "  " : "", dayShort[j]);
            }
            left(x + 18, y + h / 2 + 17, s, c.dim, 13);
            toggle(x + w - 66, y + h / 2 - 14, m.enabled);
        }
    }
    void alarm() {
        const auto &e = a.edit;
        snprintf(s, sizeof s, "Báo thức %d", a.slot + 1);
        frame(s, Key::Save, "Lưu", e.days);
        auto wheel = [&](int x, int y, int w, Key less, Key more, const char *unit, int value) {
            button(x, y, 56, 72, less, "−", c.card);
            button(x + w - 56, y, 56, 72, more, "+", c.card);
            char number[12];
            snprintf(number, sizeof number, "%02d", value);
            label(x + w / 2, y + 30, number, c.text, 76);
            label(x + w / 2, y + 80, unit, c.dim, 13);
        };
        const int w = tall ? W - 24 : (W - 36) / 2;
        wheel(12, tall ? 92 : 88, w, Key::Minus, Key::Plus, "giờ", e.minute / 60);
        wheel(tall ? 12 : W - 12 - w, tall ? 208 : 88, w, Key::Less, Key::More, "phút", e.minute % 60);
        const int y = tall ? 350 : 228, pitch = (W - 24 + 6) / 7;
        label(W / 2, y - 24, e.days ? "Lặp lại vào các ngày" : "Chọn ít nhất một ngày", e.days ? c.dim : c.red, 13);
        for (int j = 0; j < 7; j++)
            button(12 + j * pitch, y, pitch - 6, 52, plus(Key::Day0, j), dayShort[j],
                   (e.days & (1 << j)) ? c.accent : c.card);
    }
    void calendar() {
        int y, m;
        shownMonth(a, y, m);
        snprintf(s, sizeof s, a.clockReady ? "Tháng %d/%d" : "Lịch", m, y);
        frame(s);
        if (!a.clockReady) {
            para(24, H / 2 - 13, W - 48, "Chưa có giờ. Kết nối Wi-Fi để máy biết hôm nay là ngày nào.", 3, c.gold);
            return;
        }
        round(W - 30, 47, 40, Key::Next, IconForward, c.card);
        round(W - 76, 47, 40, Key::Prev, IconBack, c.card);
        if (!tall && a.month)
            button(W - 214, 29, 108, 36, Key::Today, "Hôm nay", c.card);
        if (tall && a.month)
            button(W / 2 - 70, H - 62, 140, 40, Key::Today, "Hôm nay", c.card);
        if (!g)
            return;
        const int cw = (W - 16) / 7, first = weekday(y, m, 1), days = monthDays(y, m);
        const int rows = (first + days + 6) / 7, top = 92, ch = std::min(tall ? 54 : 44, (H - 14 - top) / rows);
        for (int j = 0; j < 7; j++)
            label(8 + cw * j + cw / 2, 80, dayShort[j], j == 6 ? c.red : c.dim, 13);
        for (int d = 1; d <= days; d++) {
            int i = first + d - 1, x = 8 + i % 7 * cw, py = top + i / 7 * ch;
            bool today = !a.month && d == a.now.tm_mday;
            if (today)
                box(x + 2, py, cw - 4, ch - 2, 10, c.accent);
            auto l = lunar(y, m, d);
            unsigned main = today ? c.on : i % 7 == 6 ? c.red : c.text,
                     sub = today ? c.on : l.day == 1 || l.day == 15 ? c.gold : c.dim;
            char solar[12], moon[24];
            snprintf(solar, sizeof solar, "%d", d);
            snprintf(moon, sizeof moon, l.day == 1 ? "%d/%d" : "%d", l.day, l.month);
            if (tall) { // stacked
                label(x + cw / 2, py + ch / 2 - 10, solar, main);
                label(x + cw / 2, py + ch / 2 + 11, moon, sub, 13);
            } else { // side by side
                label(x + 20, py + ch / 2 - 1, solar, main);
                label(x + 48, py + ch / 2 + 2, moon, sub, 13);
            }
        }
    }
    void settings() {
        frame("Cài đặt");
        const int cols = tall ? 1 : 2, w = (W - 24 - (cols - 1) * 8) / cols, h = tall ? 44 : 50;
        auto item = [&](int i, Key key, unsigned icon, const char *name, const char *value) {
            int x = 12 + i % cols * (w + 8), y = 76 + i / cols * (h + (tall ? 4 : 7));
            zone(x, y, w, h, key);
            if (!g)
                return;
            box(x, y, w, h, 13, lit(key, c.card));
            glyph(x + 22, y + h / 2, icon, c.accent);
            left(x + 42, y + h / 2, name, c.text, 13);
            char cut[64];
            g->fit(value, cut, sizeof cut, w - 60 - width(name, 13), false, 13);
            right(x + w - 10, y + h / 2, cut, c.dim, 13);
        };
        char rest[24];
        int minutes = restMinutes[a.extras.rest];
        snprintf(rest, sizeof rest, minutes ? "%d phút" : "Tắt", minutes);
        item(0, launch(Page::Wifi), IconWifi, "Wi-Fi", a.wifi.current[0] ? a.wifi.current : "Chưa chọn");
        item(1, launch(Page::Display), IconSun, "Sáng và âm lượng", "");
        item(2, Key::Theme, IconTheme, "Giao diện", light ? "Sáng" : "Tối");
        item(3, Key::Turn, IconTurn, "Xoay màn hình", tall ? "Dọc" : "Ngang");
        item(4, launch(Page::Api), IconTalk, "Trợ lý AI", a.xiaozhi() ? "Xiaozhi" : "Custom");
        item(5, launch(Page::Rest), IconMoon, "Màn hình nghỉ", rest);
        item(6, launch(Page::Update), IconUpdate, "Cập nhật",
             a.update.state == Upgrade::Available ? "Có bản mới" : a.update.running);
        item(7, launch(Page::About), IconInfo, "Thông tin máy", "");
        if (a.noStorage)
            label(W / 2, H - 20, "Lỗi lưu Flash", c.red, 13);
    }
    static constexpr const char *fieldNames[ai::fields] = {"URL API", "Key", "Model", "Tên giọng",
                                                           "URL giọng", "Key giọng", "Model nghe", "Model đọc"};
    void row(int x, int y, int w, int h, int i, const char *name, const char *value, unsigned color, bool end = false) {
        const Key key = plus(Key::Field0, i);
        zone(x, y, w, h, key);
        if (!g)
            return;
        box(x, y, w, h, 10, lit(key, c.card));
        left(x + 10, y + h / 2, name, c.text, 13);
        char cut[256];
        g->fit(value, cut, sizeof cut, w - 32 - width(name, 13), end, 13);
        right(x + w - 10, y + h / 2, cut, color, 13);
    }
    void api() {
        const auto &v = a.api;
        const bool own = !a.xiaozhi();
        frame("Trợ lý AI", own ? Key::Probe : Key::None, v.busy ? "Đang thử" : "Thử API", v.ready && !v.busy);
        for (int i = 0; i < 2; i++) {
            const int w = (W - 32) / 2, x = 12 + i * (w + 8);
            if (own != (i == 1))
                zone(x, 74, w, 38, Key::Protocol); // the other choice
            box(x, 74, w, 38, 12, own == (i == 1) ? c.accent : lit(Key::Protocol, c.card));
            label(x + w / 2, 93, i ? "Custom" : "Xiaozhi", own == (i == 1) ? c.on : c.text);
        }
        if (!own) {
            para(24, 146, W - 48, "Trợ lý, giọng nói và model chọn trên xiaozhi.me. Trí nhớ hội thoại do máy chủ "
                                  "Xiaozhi quản lý.", 5, c.dim);
            return;
        }
        const int cols = tall ? 1 : 2, w = (W - 24 - (cols - 1) * 8) / cols, h = 31, step = tall ? 34 : 35;
        for (int i = 0; i < ai::fields; i++) {
            // Landscape: the chat on the left, speech on the right.
            const int x = 12 + (tall ? 0 : i / 4) * (w + 8), y = 118 + (tall ? i : i % 4) * step;
            if (i == ai::Voice) { // typed on the page of voices; its place is free
                zone(x, y, w, h, Key::Web);
                box(x, y, w, h, 10, lit(Key::Web, c.card));
                left(x + 10, y + h / 2, "Tìm web khi cần", c.text, 13);
                toggle(x + w - 56, y + 1, v.web);
                continue;
            }
            const bool shared = (i == ai::VoiceUrl || i == ai::VoiceKey) && !v.value[ai::VoiceUrl][0];
            const bool needed = !v.value[i][0] && (i == ai::Url || i == ai::Key);
            const char *value = v.value[i] + (strncmp(v.value[i], "https://", 8) ? 0 : 8);
            if (int p = i == ai::Tts ? ai::preset(value) : -1; p >= 0)
                value = ai::presets[p].name;
            row(x, y, w, h, i, i == ai::Tts ? "Giọng đọc" : fieldNames[i],
                v.value[i][0] ? value : shared ? "Dùng chung" : "Chưa có", needed ? c.gold : c.dim,
                ai::isUrl(i) && v.value[i][0]);
        }
        const int y = tall ? 400 : 270;
        const char *note = v.note[0] ? v.note : v.ready ? "Chạm Thử API để kiểm tra" : "Cần URL và key để bắt đầu";
        para(12, y, W - 24, note, tall ? 2 : 1, v.note[0] ? (v.good ? c.accent : c.red) : c.dim, 13);
        if (v.address[0]) {
            snprintf(s, sizeof s, tall ? "Nhập bằng điện thoại: %s Mã: %s" : "Điện thoại: %s • Mã: %s", v.address, v.code);
            para(12, tall ? 438 : 293, W - 24, s, tall ? 2 : 1, c.gold, 13);
        }
    }
    void voices() {
        const auto &v = a.api;
        const bool wait = a.voice == Voice::Waiting, play = a.voice == Voice::Playing;
        frame("Giọng đọc", Key::Sample, wait ? "Đang tải" : play ? "Đang đọc" : "Nghe thử", v.ready && !wait && !play);
        const int cols = tall ? 1 : 2, w = (W - 24 - (cols - 1) * 8) / cols, h = tall ? 32 : 38, step = h + (tall ? 3 : 4);
        const int chosen = ai::preset(v.value[ai::Tts]), rows = ai::presetCount / cols;
        for (int i = 0; i < ai::presetCount; i++) {
            const int x = 12 + i / rows * (w + 8), y = 76 + i % rows * step;
            const Key key = plus(Key::Voice0, i);
            zone(x, y, w, h, key);
            box(x, y, w, h, 11, i == chosen ? c.accent : lit(key, c.card));
            if (g && width(ai::presets[i].name, 13) + width(ai::presets[i].about, 13) > w - 32)
                g->clipped++;
            left(x + 12, y + h / 2, ai::presets[i].name, i == chosen ? c.on : c.text, 13);
            right(x + w - 12, y + h / 2, ai::presets[i].about, i == chosen ? c.on : c.dim, 13);
        }
        int y = 76 + rows * step + 2, x = 12;
        for (int i : {int(ai::Tts), int(ai::Voice)}) {
            row(x, y, w, 31, i, fieldNames[i], v.value[i][0] ? v.value[i] : "Chưa có", c.dim);
            tall ? y += 34 : x += w + 8;
        }
        const char *note = v.note[0]                    ? v.note
                           : a.voice == Voice::Offline ? "Chưa có Wi-Fi"
                           : a.voice == Voice::NoAudio ? "Kiểm tra loa"
                                                       : "VieNeu, Gemini cần key trong 9router";
        para(12, tall ? 439 : 298, W - 24, note, tall ? 2 : 1, v.note[0] ? (v.good ? c.accent : c.red) : c.dim, 13);
    }
    void display() {
        frame("Sáng và âm lượng");
        const int h = tall ? 64 : 56, top = tall ? 112 : 98, step = h + (tall ? 52 : 38);
        left(16, top - 14, "Độ sáng", c.dim, 13);
        slider(12, top, W - 24, h, Key::Light, IconSun, a.info.options.brightness);
        left(16, top + step - 14, "Âm lượng", c.dim, 13);
        slider(12, top + step, W - 24, h, Key::Volume, IconVolume, a.info.options.volume);
        if (!a.info.options.volume)
            label(W / 2, top + 2 * step - 14, "Báo thức cũng sẽ không có tiếng", c.red, 13);
    }
    void wifi() {
        const auto &w = a.wifi;
        frame("Wi-Fi", Key::Rescan, w.scanning ? "Đang quét" : "Quét lại");
        const char *format = nullptr, *who = w.current;
        unsigned color = c.gold;
        switch (w.outcome) {
        case Outcome::Joining:
            format = "Đang kết nối %s...", who = w.target;
            break;
        case Outcome::WrongPassword:
            format = "Sai mật khẩu: %s", who = w.target, color = c.red;
            break;
        case Outcome::NotFound:
            format = "Không thấy mạng: %s", who = w.target, color = c.red;
            break;
        case Outcome::Failed:
            format = "Không kết nối được: %s", who = w.target, color = c.red;
            break;
        default:
            break;
        }
        if (!format) {
            if (!w.current[0])
                format = "Chọn mạng 2,4 GHz bên dưới";
            else if (w.link == Link::Connected)
                format = "Đang dùng: %s", color = c.accent;
            else
                format = "Đang kết nối: %s";
        }
        char name[256];
        if (g) {
            g->fit(who, name, sizeof name, W - 180, false, 13);
            snprintf(s, sizeof s, format, name);
            label(W / 2, 82, s, color, 13);
        }
        const int rows = a.wifiRows(), h = tall ? 42 : 38;
        for (int i = 0; i < rows; i++) {
            const int index = w.top + i, y = 98 + (h + 4) * i;
            if (index >= w.count)
                break;
            const auto &n = w.list[index];
            Key key = plus(Key::Net0, i);
            zone(12, y, W - 24, h, key);
            if (!g)
                continue;
            bool active = w.link == Link::Connected && !strcmp(n.ssid, w.current);
            unsigned fg = active ? c.on : c.text;
            box(12, y, W - 24, h, 12, active ? c.accent : lit(key, c.card));
            g->fit(n.ssid, name, sizeof name, W - 130, false);
            left(26, y + h / 2, name, fg);
            if (!n.secure)
                right(W - 56, y + h / 2, "Mở", active ? c.on : c.gold, 13);
            bars(W - 44, y + h / 2 + 7, strength(n.rssi), fg, active ? mix(c.accent, c.on, 100) : c.line);
        }
        if (!w.count)
            para(24, 170, W - 48, w.scanning ? "Đang quét mạng..." : "Không thấy mạng 2,4 GHz nào", 2, c.dim);
        const int by = H - 48, side = 58;
        const bool more = w.count > rows;
        if (more) {
            button(12, by, side, 34, Key::Up, "▲", w.top > 0 ? c.key : c.card);
            button(18 + side, by, side, 34, Key::Down, "▼", w.top + rows < w.count ? c.key : c.card);
        }
        const int x = more ? 24 + 2 * side : 12;
        button(x, by, W - 12 - x, 34, Key::Hidden, "Nhập mạng ẩn", c.card);
    }
    void keys() {
        const auto &e = a.entry;
        box(0, 0, W, H, 0, c.back);
        const int fy = tall ? 62 : 6, fx = tall ? 8 : 92, fw = tall ? W - 16 : W - 184, fh = 42;
        button(6, 6, 80, 42, Key::Back, "Hủy", c.card);
        button(W - 86, 6, 80, 42, Key::Reveal, e.hide ? "Hiện" : "Ẩn", c.card);
        size_t n = strlen(e.text);
        if (g) {
            box(fx, fy, fw, fh, 12, c.key);
            char shown[sizeof e.text * 3] = {}, name[256];
            if (e.hide && !e.naming)
                for (size_t i = 0; i < n; i++)
                    memcpy(shown + i * 3, "•", 4);
            else
                memcpy(shown, e.text, n + 1);
            g->fit(shown, name, sizeof name, fw - 24, true);
            left(fx + 10, fy + fh / 2, name, c.text);
            box(fx + 11 + width(name, 18), fy + 8, 2, 26, 0, c.accent); // cursor
            if (e.field >= 0 && e.invalid)
                snprintf(s, sizeof s, "%s", ai::isUrl(e.field) ? "Cần https://, hoặc http:// trong mạng nhà"
                                                               : "Có ký tự không dùng được");
            else if (e.field >= 0)
                snprintf(s, sizeof s, "%s • %d ký tự • Để trống để xóa", fieldNames[e.field], int(n));
            else if (e.invalid)
                snprintf(s, sizeof s, "%s", e.naming ? "Nhập tên mạng trước" : "Mật khẩu cần 8–63 ký tự");
            else if (e.naming)
                snprintf(s, sizeof s, "Tên mạng ẩn • %d ký tự", int(n));
            else {
                g->fit(e.ssid, name, sizeof name, W / 2, false, 13);
                snprintf(s, sizeof s, "%s • %d ký tự", name, int(n));
            }
            label(W / 2, tall ? 124 : 64, s, e.invalid ? c.red : c.gold, 13);
        }
        const int step = tall ? 74 : 59, top = tall ? 160 : 78, pitch = tall ? 31 : 47, x0 = (W - pitch * 10) / 2;
        for (int r = 0; r < 3; r++)
            for (int i = 0; i < 10; i++) {
                char text[4] = {keyChar(e.layer, r * 10 + i), 0};
                const char *cap = text;
                Key key = plus(Key::Char0, r * 10 + i);
                unsigned fill = c.card;
                if (r == 2 && i == 0) {
                    key = Key::Shift;
                    cap = e.layer < 2 ? "↑" : e.layer == 2 ? "#+=" : "123";
                    fill = e.layer == 1 || e.layer == 3 ? c.accent : c.key;
                } else if (r == 2 && i == 9)
                    key = Key::Erase, cap = "←", fill = c.key;
                const int x = x0 + i * pitch, y = top + r * step;
                // Touch areas meet, so a press between two keys still counts.
                zone(x, y, pitch, step, key);
                box(x + 1, y + 2, pitch - 3, step - 6, 8, lit(key, fill));
                if (g)
                    label(x + pitch / 2, y + step / 2 - 1, cap, fill == c.accent ? c.on : c.text,
                          tall && cap[1] && cap[0] < 127 && cap[0] > 0 ? 13 : 18);
            }
        const int y = top + 3 * step + 2, h = step - 6, a0 = tall ? 70 : 90, a2 = tall ? 104 : 141;
        button(6, y, a0, h, Key::Mode, e.layer < 2 ? "123" : "ABC", c.key);
        button(a0 + 12, y, W - a0 - a2 - 24, h, Key::Space, "Dấu cách", c.card);
        button(W - a2 - 6, y, a2, h, Key::Connect, e.field >= 0 ? "Lưu" : e.naming ? "Tiếp" : "Kết nối", c.accent);
    }
    void update() {
        const auto &u = a.update;
        frame("Cập nhật");
        char text[96];
        snprintf(s, sizeof s, "Đang chạy v%s", u.running);
        label(W / 2, 92, s, c.dim, 13);
        const char *format = "Chạm để kiểm tra bản mới";
        unsigned color = c.gold;
        switch (u.state) {
        case Upgrade::Checking:
            format = "Đang kiểm tra bản mới...";
            break;
        case Upgrade::Latest:
            format = "Đang dùng bản mới nhất", color = c.accent;
            break;
        case Upgrade::NoServer:
            format = "Không đọc được máy chủ cập nhật", color = c.red;
            break;
        case Upgrade::Done:
            format = "Xong • Đang khởi động lại", color = c.accent;
            break;
        case Upgrade::Failed:
            format = "Ghi không thành công • Bản cũ vẫn chạy", color = c.red;
            break;
        case Upgrade::BadFile:
            format = "Tệp không phải firmware của mạch này", color = c.red;
            break;
        default:
            break;
        }
        if (u.state == Upgrade::Available)
            snprintf(text, sizeof text, "Có bản mới v%s", u.latest);
        else if (u.state == Upgrade::Downloading)
            snprintf(text, sizeof text, "Đang tải và ghi • %d%%", u.percent);
        else if (u.state == Upgrade::Receiving)
            snprintf(text, sizeof text, "Đang nhận tệp • %d%%", u.percent);
        else
            snprintf(text, sizeof text, "%s", format);
        para(16, 120, W - 32, text, 2, color);
        const int by = tall ? 176 : 144;
        if (u.state == Upgrade::Downloading || u.state == Upgrade::Receiving) {
            box(12, by, W - 24, 56, 14, c.card);
            box(12, by, std::max(28, (W - 24) * u.percent / 100), 56, 14, c.accent);
        } else if (u.state == Upgrade::Available) {
            snprintf(s, sizeof s, "Cài bản v%s", u.latest);
            button(12, by, W - 24, 56, Key::Check, s, c.accent);
        } else
            button(12, by, W - 24, 56, Key::Check, u.busy() ? "Vui lòng đợi" : "Kiểm tra bản mới", c.card);
        const int y = by + 86;
        if (!a.online)
            para(16, y, W - 32, "Kết nối Wi-Fi để cập nhật", 2, c.gold);
        else if (u.address[0]) {
            int n = para(16, y, W - 32, "Hoặc dùng điện thoại cùng Wi-Fi, mở trang:", 3, c.dim, 13);
            label(W / 2, y + n * 21 + 8, u.address, c.accent);
        }
    }
    void radio() {
        frame(tall ? "Radio" : "Radio Việt Nam", Key::Stop, "Dừng", a.tuned >= 0);
        const char *status = "Chọn kênh để nghe";
        unsigned color = c.dim;
        if (a.radio.state == desk::Tune::NoMemory)
            status = "Không đủ bộ nhớ để phát", color = c.red;
        else if (a.tuned >= 0 && !a.online)
            status = "Chưa có Wi-Fi", color = c.red;
        else if (a.tuned >= 0 && a.radio.state == desk::Tune::Playing) {
            snprintf(s, sizeof s, "Đang phát %s", stations[a.tuned].name);
            status = s, color = c.accent;
        } else if (a.tuned >= 0 && a.radio.state == desk::Tune::Retrying)
            status = "Kênh không phản hồi • Đang thử lại", color = c.red;
        else if (a.tuned >= 0)
            status = "Đang kết nối...", color = c.gold;
        label(W / 2, 82, status, color, 13);
        const int cols = tall ? 2 : 3, pitch = (W - 24 + 8) / cols, step = tall ? 50 : 42;
        for (int i = 0; i < stationCount; i++)
            button(12 + i % cols * pitch, 98 + i / cols * step, pitch - 8, step - 6, plus(Key::Station0, i),
                   stations[i].name, i == a.tuned ? c.accent : c.card);
        slider(12, H - 56 - (tall ? 8 : 0), W - 24, 40, Key::Volume, IconVolume, a.info.options.volume);
    }
    void merge() {
        const auto &m = a.merge;
        const Board b = mergeBoard(a);
        box(0, 0, W, H, 0, c.back);
        if (g)
            for (int y = 0; y < games::Merge::rows; y++)
                for (int x = 0; x < games::Merge::cols; x++) {
                    int v = m.cell[y][x], px = b.x + x * b.dx, py = b.y + y * b.dy;
                    // Cool to warm along the app's own accent colours.
                    static constexpr unsigned night[] = {0x18243a, 0x2c4a68, 0x2f6277, 0x2f7d80, 0x3a9a8c,
                                                         0x62e3cc, 0xa5e89a, 0xffcf7a, 0xffb26b, 0xff967e},
                                              noon[] = {0xdfe7f1, 0xc9dbec, 0xb0d3dd, 0x8fc7c6, 0x4f9f97,
                                                        0x086b61, 0x3f6f2a, 0x95510b, 0xa0441c, 0xad3930};
                    int step = std::min(v, 9);
                    box(px, py, b.dx - 6, b.dy - 6, 12, (light ? noon : night)[step]);
                    if (v) {
                        snprintf(s, sizeof s, "%lu", 1ul << v);
                        unsigned text = light ? (step < 4 ? c.text : 0xffffff) : step < 5 ? c.text : c.on;
                        label(px + b.dx / 2 - 3, py + b.dy / 2 - 3, s, text, v < (tall ? 7 : 10) ? 26 : v < (tall ? 10 : 14) ? 18 : 13);
                    }
                }
        char score[16], best[16];
        snprintf(score, sizeof score, "%lu", (unsigned long)m.score);
        snprintf(best, sizeof best, "%lu", (unsigned long)std::max(m.score, a.extras.best));
        const char *fresh = a.sure ? "Bỏ ván?" : "Ván mới";
        const unsigned freshFill = a.sure ? c.gold : m.over ? c.accent : c.card;
        if (tall) {
            round(28, 36, 40, Key::Back, IconBack, c.card);
            label(116, 24, "Điểm", c.gold, 13);
            label(116, 46, score, c.text);
            label(230, 24, "Kỷ lục", c.gold, 13);
            label(230, 46, best, c.text);
            label(W / 2, 388, m.over ? "Hết nước đi" : "Vuốt để dồn ô, hai số bằng nhau gộp lại", m.over ? c.red : c.dim, 13);
            button(12, 408, 144, 50, Key::Undo, "Hoàn tác", m.canUndo ? c.key : c.card);
            button(164, 408, 144, 50, Key::New, fresh, freshFill);
        } else {
            round(W - 57, 30, 40, Key::Back, IconBack, c.card);
            label(419, 72, "Điểm", c.gold, 13);
            label(419, 94, score, c.text);
            label(419, 126, "Kỷ lục", c.gold, 13);
            label(419, 148, best, c.text);
            if (m.over)
                label(419, 182, "Hết nước đi", c.red, 13);
            button(366, 204, 106, 46, Key::Undo, "Hoàn tác", m.canUndo ? c.key : c.card);
            button(366, 258, 106, 46, Key::New, fresh, freshFill);
        }
    }
    void shikaku() {
        const auto &q = a.shikaku;
        const Square b = shikakuBoard(a);
        const int n = b.n, side = b.size * n;
        // Neighbours differ most of the time; the frame tells them apart anyway.
        static constexpr unsigned night[] = {0x1f5f6b, 0x4a3f7a, 0x6b4a2a, 0x2c5c3c, 0x6a3550, 0x2b4d80},
                                  noon[] = {0xb5e2dd, 0xd3cbf3, 0xf6d9b0, 0xc2e6c8, 0xf3c6d8, 0xbcd5f6};
        box(0, 0, W, H, 0, c.back);
        box(b.x - 2, b.y - 2, side + 4, side + 4, 4, c.line);
        for (int i = 0; g && i < n * n; i++)
            box(b.x + i % n * b.size, b.y + i / n * b.size, b.size - 1, b.size - 1, 0, c.card);
        auto area = [&](const games::Area &r, unsigned edge, unsigned fill) {
            const int x = b.x + r.x * b.size, y = b.y + r.y * b.size, w = r.w * b.size - 1, h = r.h * b.size - 1;
            box(x, y, w, h, 6, edge);
            box(x + 2, y + 2, w - 4, h - 4, 4, fill);
        };
        for (int i = 0; g && i < q.count; i++) {
            const auto &r = q.drawn[i];
            const bool good = q.fits(r);
            area(r, good ? c.accent : c.red, good ? (light ? noon : night)[(r.x + r.y * 2 + r.w) % 6] : c.back);
        }
        if (q.trial.w)
            area(q.trial, c.gold, c.key);
        for (int i = 0; g && i < n * n; i++)
            if (q.clue[i]) {
                snprintf(s, sizeof s, "%d", q.clue[i]);
                label(b.x + i % n * b.size + b.size / 2, b.y + i / n * b.size + b.size / 2, s, c.text, n < 10 ? 26 : 18);
            }
        static const char *levels[] = {"Mức: Dễ", "Mức: Vừa", "Mức: Khó"};
        const char *fresh = a.sure ? "Bỏ ván?" : "Ván mới";
        const unsigned freshFill = a.sure ? c.gold : q.solved ? c.accent : c.card;
        char state[40];
        if (q.solved)
            snprintf(state, sizeof state, "Hoàn thành!");
        else if (q.trial.w)
            snprintf(state, sizeof state, "%d × %d = %d", q.trial.w, q.trial.h, q.trial.size());
        else {
            int covered = 0;
            for (int i = 0; i < q.count; i++)
                covered += q.drawn[i].size();
            snprintf(state, sizeof state, "Đã chia %d/%d ô", covered, n * n);
        }
        const unsigned color = q.solved ? c.accent : q.trial.w ? c.gold : c.dim;
        const char *help = "Kéo khoanh hình chữ nhật quanh một số, số ô bằng số đó. Chạm để xóa.";
        if (tall) {
            round(28, 32, 40, Key::Back, IconBack, c.card);
            button(60, 13, 120, 38, Key::Level, levels[q.level], c.card);
            button(188, 13, 124, 38, Key::New, fresh, freshFill);
            label(100, 392, state, color);
            button(212, 374, 100, 36, Key::Clear, "Xóa hết", c.card);
            para(12, 424, W - 24, help, 2, c.dim, 13);
        } else {
            round(344, 30, 40, Key::Back, IconBack, c.card);
            button(372, 11, 100, 38, Key::Clear, "Xóa hết", c.card);
            label(397, 76, state, color, q.trial.w || q.solved ? 18 : 13);
            para(322, 104, 150, help, 5, c.dim, 13);
            button(324, 214, 148, 44, Key::Level, levels[q.level], c.card);
            button(324, 264, 148, 44, Key::New, fresh, freshFill);
        }
    }
    void sky(int cx, int cy, int code, bool day, int size) {
        const auto k = info::sky(code);
        const unsigned icon = k == info::Sky::Clear    ? (day ? IconSun : IconMoon)
                              : k == info::Sky::Partly ? (day ? IconPartly : IconCloud)
                              : k == info::Sky::Cloudy ? IconCloud
                              : k == info::Sky::Fog    ? IconFog
                              : k == info::Sky::Rain   ? IconRain
                                                       : IconStorm;
        glyph(cx, cy, icon, k == info::Sky::Clear || k == info::Sky::Partly ? c.gold : k == info::Sky::Rain || k == info::Sky::Storm ? c.accent : c.text, size);
    }
    static int whole(float t) { return int(std::lround(t)); }
    void weather() {
        const auto &w = a.weather;
        frame("Thời tiết", Key::Choose, info::cities[a.picks.city].name);
        const bool known = w.city == a.picks.city;
        if (!known) {
            const bool failed = w.state == info::Load::Failed;
            glyph(W / 2, H / 2 - 40, IconPartly, c.accent, 34);
            para(24, H / 2, W - 48, !a.online ? "Chưa có Wi-Fi" : failed ? "Không lấy được thời tiết. Máy sẽ tự thử lại." : "Đang tải...",
                 3, a.online && !failed ? c.dim : c.red);
            return;
        }
        const int cw = tall ? W - 24 : 196, ch = tall ? 134 : 224;
        zone(12, 76, cw, ch, Key::Fetch);
        box(12, 76, cw, ch, 16, lit(Key::Fetch, c.card));
        char line[64];
        snprintf(s, sizeof s, "%d°", whole(w.now));
        snprintf(line, sizeof line, "Cảm giác %d° • Ẩm %d%%", whole(w.feels), w.humidity);
        const char *state = w.state == info::Load::Busy ? "Đang tải..." : w.state == info::Load::Failed ? "Chưa cập nhật được" : "Nguồn: Open-Meteo";
        const unsigned mood = w.state == info::Load::Failed ? c.red : c.dim;
        if (tall) {
            label(94, 128, s, c.text, 76);
            sky(212, 104, w.code, w.day, 34);
            label(212, 138, info::skyName(w.code), c.text);
            label(212, 166, line, c.dim, 13);
            snprintf(s, sizeof s, "Gió %d km/h • %s", whole(w.wind), state);
            label(W / 2, 194, s, mood, 13);
        } else {
            sky(110, 104, w.code, w.day, 34);
            label(110, 164, s, c.text, 76);
            label(110, 216, info::skyName(w.code), c.text);
            label(110, 242, line, c.dim, 13);
            snprintf(s, sizeof s, "Gió %d km/h", whole(w.wind));
            label(110, 262, s, c.dim, 13);
            label(110, 282, state, mood, 13);
        }
        const int x = tall ? 12 : 216, rw = tall ? W - 24 : W - 228, y = tall ? 216 : 76;
        box(x, y, rw, 92, 14, c.card);
        for (int i = 0; g && i < info::Weather::hours; i++) {
            const auto &h = w.hour[i];
            const int cx = x + 6 + (rw - 12) * (2 * i + 1) / (2 * info::Weather::hours);
            snprintf(s, sizeof s, "%dh", h.hour);
            label(cx, y + 14, i ? s : "Bây giờ", c.dim, 13);
            sky(cx, y + 35, h.code, h.hour >= 6 && h.hour < 18, 22);
            snprintf(s, sizeof s, "%d°", whole(h.t));
            label(cx, y + 58, s, c.text);
            snprintf(s, sizeof s, "%d%%", h.rain);
            label(cx, y + 79, s, h.rain >= 50 ? c.accent : c.dim, 13);
        }
        const int dy = y + 98, step = tall ? 28 : 25;
        box(x, dy, rw, step * info::Weather::days + (tall ? 6 : 1), 14, c.card);
        for (int i = 0; g && i < info::Weather::days; i++) {
            const auto &d = w.next[i];
            const int cy = dy + step / 2 + i * step + (tall ? 3 : 1);
            left(x + 12, cy, i ? dayShort[d.weekday] : "Nay", c.text, 13);
            sky(x + rw * 5 / 16, cy, d.code, true, 22);
            snprintf(s, sizeof s, "%d%%", d.rain);
            right(x + rw * 9 / 16, cy, s, d.rain >= 50 ? c.accent : c.dim, 13);
            snprintf(s, sizeof s, "%d° / %d°", whole(d.low), whole(d.high));
            right(x + rw - 12, cy, s, c.text, 13);
        }
    }
    // Rows of choices, some of them on.
    template <class Name, class On> void choices(Key base, int count, int cols, int h, int step, Name name, On on) {
        const int pitch = (W - 24 + 8) / cols;
        for (int i = 0; i < count; i++) {
            const int x = 12 + i % cols * pitch, y = 76 + i / cols * step;
            const Key key = plus(base, i);
            zone(x, y, pitch - 8, h, key);
            box(x, y, pitch - 8, h, 11, on(i) ? c.accent : lit(key, c.card));
            if (g && width(name(i), 13) > pitch - 12)
                g->clipped++;
            label(x + pitch / 2 - 4, y + h / 2, name(i), on(i) ? c.on : c.text, 13);
        }
    }
    void cities() {
        frame("Chọn nơi");
        choices(Key::City0, info::cityCount, tall ? 2 : 3, tall ? 36 : 34, tall ? 42 : 38,
                [](int i) { return info::cities[i].name; }, [&](int i) { return i == a.picks.city; });
    }
    void kinds() {
        frame("Chọn loại");
        snprintf(s, sizeof s, a.full ? "Chọn từ 2 đến %d loại" : "%d/10 loại", a.full ? info::shownMost : a.picks.count());
        if (g)
            right(W - 14, 47, s, a.full ? c.gold : c.dim, 13);
        choices(Key::Kind0, info::kindCount, tall ? 2 : 3, tall ? 36 : 34, tall ? 42 : 38,
                [](int i) { return info::kinds[i].name; }, [&](int i) { return bool(a.picks.shown >> i & 1); });
    }
    void money() {
        const auto &m = a.money;
        const bool busy = m.state == info::Load::Busy;
        frame("Tỷ giá", Key::Fetch, busy ? "Đang tải" : "Cập nhật");
        const int cols = tall ? 1 : 2, w = (W - 24 - (cols - 1) * 8) / cols, h = tall ? 28 : 29, step = tall ? 32 : 33;
        const int count = a.picks.count(), rows = info::shownMost / cols;
        const bool failed = m.state == info::Load::Failed;
        if (!a.online && !m.time)
            snprintf(s, sizeof s, "Chưa có Wi-Fi");
        else if (m.time) {
            const int64_t t = m.time + zone_;
            snprintf(s, sizeof s, "%s%02d:%02d • %s %s%s", failed ? "Thiếu nguồn • " : "",
                     int(t / 3600 % 24), int(t / 60 % 60), a.converting ? "Đổi từ" : "Giá theo",
                     info::kinds[a.picks.base].code, failed ? "" : " • Chạm dòng để đổi");
        } else
            snprintf(s, sizeof s, failed ? "Không lấy được tỷ giá. Máy sẽ tự thử lại." : "Đang tải...");
        label(W / 2, 82, s, failed || (!a.online && !m.time) ? c.red : c.dim, 13);
        for (int row = 0; row < count && row < info::shownMost; row++) {
            const int i = a.picks.at(row), x = 12 + row / rows * (w + 8), y = 94 + row % rows * step;
            const bool base = i == a.picks.base;
            const Key key = plus(Key::Row0, row);
            zone(x, y, w, step, key);
            if (!g)
                continue;
            box(x, y, w, h, 9, base ? c.accent : lit(key, c.card));
            char value[48], name[48];
            const double v = a.converting ? (base ? a.amount : m.convert(a.amount, a.picks.base, i))
                                          : (base ? 1 : m.convert(1, i, a.picks.base));
            if (v > 0)
                info::price(v, value, sizeof value);
            else
                strcpy(value, "--");
            g->fit(info::kinds[i].name, name, sizeof name, w - 30 - width(value, 13), false, 13);
            left(x + 10, y + h / 2, name, base ? c.on : c.text, 13);
            right(x + w - 10, y + h / 2, value, base ? c.on : v > 0 ? c.gold : c.dim, 13);
        }
        const int by = tall ? 416 : 264, bh = tall ? 30 : 32;
        button(12, by, 112, bh, Key::Convert, a.converting ? "Bảng giá" : "Đổi tiền", c.key);
        button(132, by, 112, bh, Key::Choose, "Chọn loại", c.key);
        if (a.converting)
            button(252, by, tall ? 56 : 80, bh, Key::More10, "× 10", c.key);
        const char *from = "ExchangeRate-API, SJC, Gold-API";
        if (tall)
            label(W / 2, 457, from, c.dim, 13);
        else if (!a.converting)
            para(252, by + 8, W - 260, from, 2, c.dim, 13);
    }
    void calculator() {
        const auto &q = a.calc;
        box(0, 0, W, H, 0, c.back);
        const int top = tall ? 60 : 8, dw = tall ? W - 16 : W - 68, dh = tall ? 104 : 84;
        round(tall ? 28 : 30, tall ? 32 : 30, 40, Key::Back, IconBack, c.card);
        if (tall)
            left(58, 32, "Máy tính", c.text);
        const int x0 = tall ? 8 : 60;
        box(x0, top, dw, dh, 14, c.card);
        if (g) {
            char text[128], shown[160];
            q.show(text, sizeof text);
            g->fit(text[0] ? text : "0", shown, sizeof shown, dw - 24, true, q.done ? 26 : 18);
            right(x0 + dw - 12, top + (tall ? 34 : 26), shown, c.text, q.done ? 26 : 18);
            const bool partial = q.fault == calc::Fault::Unfinished;
            if (q.fault == calc::Fault::None && !q.done) {
                calc::number(q.value, text, sizeof text, calc::Calculator::decimals(q.value));
                snprintf(shown, sizeof shown, "= %s", text);
                right(x0 + dw - 12, top + dh - 26, shown, c.accent, width(shown, 26) > dw - 24 ? 18 : 26);
            } else if (!partial && !q.done)
                right(x0 + dw - 12, top + dh - 24, q.fault == calc::Fault::Zero ? "Không chia được cho 0" : "Số quá lớn", c.red);
        }
        const char *order = tall ? "C(%/789*456-123+0.B=" : "789/C456*B123-(0.%+=";
        const int cols = tall ? 4 : 5, rows = 20 / cols, ky = top + dh + 8;
        const int kw = (W - 16 + 6) / cols, kh = (H - (tall ? 14 : 12) - ky + 6) / rows;
        for (int i = 0; i < 20; i++) {
            const char k = order[i];
            const Key key = plus(Key::Calc0, int(strchr(calc::keys, k) - calc::keys));
            const int x = 8 + i % cols * kw, y = ky + i / cols * kh;
            const bool digit = (k >= '0' && k <= '9') || k == '.';
            const char plain[2] = {k == '.' ? ',' : k, 0};
            const char *cap = k == '(' ? "( )" : k == '*' ? "×" : k == '/' ? "÷" : k == '-' ? "−" : k == 'B' ? "Xóa" : plain;
            zone(x, y, kw - 6, kh - 6, key);
            box(x, y, kw - 6, kh - 6, 12, lit(key, k == '=' ? c.accent : digit ? c.card : c.key));
            label(x + kw / 2 - 3, y + kh / 2 - 3, cap, k == '=' ? c.on : k == 'C' ? c.red : digit ? c.text : c.gold,
                  k == 'C' || k == 'B' ? 18 : 26);
        }
    }
    void rest() {
        frame("Màn hình nghỉ");
        para(16, 92, W - 32, "Tự bật khi không chạm (phút)", 2, c.dim, 13);
        const int pitch = (W - 24 + 8) / 5;
        for (int i = 0; i < 5; i++) {
            snprintf(s, sizeof s, i ? "%d" : "Tắt", restMinutes[i]);
            button(12 + i * pitch, 114, pitch - 8, 56, plus(Key::Rest0, i), s, i == a.extras.rest ? c.accent : c.card);
        }
        para(16, 198, W - 32, "Đồng hồ lớn trên nền đen, màn hình tối bớt. Chạm để trở lại.", 3, c.dim, 13);
        button(12, H - 84, W - 24, 62, Key::RestNow, "Bật ngay", c.accent);
    }
    void about() {
        frame("Thông tin máy");
        if (!g)
            return;
        char value[64];
        const int h = tall ? 46 : 34;
        int y = 76;
        auto item = [&](const char *name, const char *text) {
            char cut[80];
            box(12, y, W - 24, h, 11, c.card);
            left(26, y + h / 2, name, c.dim, 13);
            g->fit(text, cut, sizeof cut, W - 64 - width(name, 13), false, 13);
            right(W - 26, y + h / 2, cut, c.text, 13);
            y += h + 4;
        };
        item("Phiên bản", a.update.running);
        item("Mạch", "Freenove FNK0104N");
        item("Wi-Fi", a.online ? a.wifi.current : "Chưa kết nối");
        snprintf(value, sizeof value, "%d KB", a.freeKb);
        item("RAM trong còn trống", value);
        snprintf(value, sizeof value, "%d giờ %d phút", a.upMinutes / 60, a.upMinutes % 60);
        item("Đã chạy", value);
        snprintf(value, sizeof value, a.fps ? "%d hình/giây" : "Chưa đo", a.fps);
        item("Hiệu ứng gần nhất", value);
    }
    void alert() {
        box(0, 0, W, H, 0, c.back);
        const auto flags = a.ringing ? a.ringing : a.missed;
        glyph(W / 2, tall ? 70 : 34, IconAlarm, a.ringing ? c.gold : c.red, 34);
        int y = tall ? 120 : 74;
        label(W / 2, y, a.ringing ? "ĐẾN GIỜ" : "HẸN ĐÃ LỠ", a.ringing ? c.gold : c.red);
        y += 34;
        if (flags & timerBit) {
            label(W / 2, y, a.ringing ? "Đã hết giờ đếm ngược" : "Hẹn giờ đã kết thúc", c.text);
            y += 30;
        }
        if (flags & unanchoredBit)
            y += 26 * para(16, y, W - 32, "Hẹn đặt khi chưa có giờ đã bị ngắt", 2, c.text) + 4;
        for (unsigned i = 0; i < slots; i++)
            if (flags & alarmBit(i)) {
                int m = a.info.alarms[i].minute;
                snprintf(s, sizeof s, "Báo thức %u    %02d:%02d", i + 1, m / 60, m % 60);
                label(W / 2, y, s, c.text);
                y += 30;
            }
        // Any touch dismisses; the button only says so.
        zone(0, 0, W, H, Key::Back);
        box(12, H - 74, W - 24, 60, 14, c.accent);
        label(W / 2, H - 44, a.ringing ? "Tắt chuông" : "Đã xem", c.on);
    }
    void saver() {
        zone(0, 0, W, H, Key::Back);
        if (!g)
            return;
        box(0, 0, W, H, 0, 0x000000);
        const auto &t = a.now;
        const int y = tall ? 322 : 208;
        if (a.clockReady) {
            if (tall) {
                snprintf(s, sizeof s, "%02d", t.tm_hour);
                label(W / 2, 96, s, 0xf3f7fa, 130);
                snprintf(s, sizeof s, "%02d", t.tm_min);
                label(W / 2, 226, s, 0x5fe0c8, 130);
            } else {
                clockText(t.tm_hour * 60 + t.tm_min);
                label(W / 2, 108, s, 0xf3f7fa, 130);
            }
            snprintf(s, sizeof s, "%s, %02d/%02d/%04d", dayNames[t.tm_wday], t.tm_mday, t.tm_mon + 1, t.tm_year + 1900);
            label(W / 2, y, s, 0xf3f7fa);
            auto date = lunar(t.tm_year + 1900, t.tm_mon + 1, t.tm_mday);
            snprintf(s, sizeof s, "Âm lịch %02d/%02d%s", date.day, date.month, date.leap ? " nhuận" : "");
            label(W / 2, y + 32, s, 0xffcf7a);
        } else
            label(W / 2, tall ? 160 : 108, tall ? "--" : "--:--", 0xf3f7fa, 130);
        if (a.seconds) {
            snprintf(s, sizeof s, "Hẹn giờ còn %02d:%02d", a.seconds / 60, a.seconds % 60);
            label(W / 2, y + 74, s, 0x5fe0c8);
        } else if (a.tuned >= 0) {
            snprintf(s, sizeof s, "Đang phát %s", stations[a.tuned].name);
            label(W / 2, y + 74, s, 0x5fe0c8);
        }
    }
    void run() {
        switch (a.visible()) {
        case Page::Home: home(); break;
        case Page::Talk: talk(); break;
        case Page::Timer: timer(); break;
        case Page::Alarms: alarms(); break;
        case Page::Alarm: alarm(); break;
        case Page::Calendar: calendar(); break;
        case Page::Settings: settings(); break;
        case Page::Display: display(); break;
        case Page::Wifi: wifi(); break;
        case Page::Keys: keys(); break;
        case Page::Update: update(); break;
        case Page::Radio: radio(); break;
        case Page::Merge: merge(); break;
        case Page::Shikaku: shikaku(); break;
        case Page::Weather: weather(); break;
        case Page::Cities: cities(); break;
        case Page::Money: money(); break;
        case Page::Kinds: kinds(); break;
        case Page::Calc: calculator(); break;
        case Page::Rest: rest(); break;
        case Page::About: about(); break;
        case Page::Api: api(); break;
        case Page::Voices: voices(); break;
        case Page::Sheet: sheet(); break;
        case Page::Alert: alert(); break;
        case Page::Saver: saver(); break;
        }
    }
};
} // namespace

int draw(const Screen &screen, const uint16_t *wall, uint16_t *pixels, const unsigned char *font, size_t length) {
    fontIndex.build(font, length);
    Canvas g{pixels, screen.width(), screen.height()};
    Ui{screen, &g, wall, nullptr, nullptr}.run();
    return g.clipped;
}
void walk(const Screen &screen, void (*visit)(const Zone &, void *), void *context) {
    Ui{screen, nullptr, nullptr, visit, context}.run();
}
Zone find(const Screen &screen, int x, int y) {
    struct Hit {
        int x, y;
        Zone zone;
    } hit{x, y, {}};
    walk(screen, [](const Zone &z, void *p) {
        auto &h = *static_cast<Hit *>(p);
        if (h.zone.key == Key::None && z.has(h.x, h.y))
            h.zone = z;
    }, &hit);
    return hit.zone;
}
bool spot(const Screen &screen, Key key, Zone &zone) {
    struct Want {
        Key key;
        Zone zone;
    } want{key, {}};
    walk(screen, [](const Zone &z, void *p) {
        auto &w = *static_cast<Want *>(p);
        if (z.key == w.key)
            w.zone = z;
    }, &want);
    zone = want.zone;
    return zone.key != Key::None;
}
// A drawn landscape: sky, a low sun or moon, and three ridges in the mist.
void paintWall(uint16_t *pixels, int W, int H, bool light) {
    static constexpr unsigned night[] = {0x0a1130, 0x27306a, 0x8a4f7d, 0xe58a6f}, noon[] = {0x1f5c9c, 0x3f88c0, 0x74b4d4, 0xc4dfe0};
    static constexpr unsigned ridgeNight[] = {0x6a3f6e, 0x372a5a, 0x141a3a}, ridgeNoon[] = {0x5f9fb4, 0x35788c, 0x1c5262};
    const unsigned *sky = light ? noon : night, *ridge = light ? ridgeNoon : ridgeNight;
    static constexpr uint8_t bayer[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};
    const int cx = W * 86 / 100, cy = H * 53 / 100, R = H / 13, glow = H * 2 / 5;
    for (int x = 0; x < W; x++) {
        const float u = float(x) / 480;
        float top[3];
        top[0] = H * (.62f - .06f * std::sin(u * 7.1f + .6f) - .03f * std::sin(u * 17.f + 2));
        top[1] = H * (.72f - .07f * std::sin(u * 5.3f + 2.4f) - .02f * std::sin(u * 23.f));
        top[2] = H * (.85f - .05f * std::sin(u * 6.4f + 4.1f) - .02f * std::sin(u * 15.f + 1));
        for (int y = 0; y < H; y++) {
            int layer = y >= top[2] ? 2 : y >= top[1] ? 1 : y >= top[0] ? 0 : -1;
            unsigned c;
            if (layer < 0) {
                int k = std::min(767, y * 768 * 100 / (H * 66)), i = k / 256;
                c = mix(sky[i], sky[i + 1], k % 256);
                int d2 = (x - cx) * (x - cx) + (y - cy) * (y - cy);
                if (d2 < glow * glow) {
                    int f = 256 - d2 * 256 / (glow * glow);
                    c = mix(c, 0xffe3b0, f * f >> 10);
                }
                if (d2 < R * R)
                    c = light ? 0xfff0d0 : 0xffdcae;
            } else {
                // Lighter towards the foot of each ridge, as in mist.
                int k = std::min(200, int((y - top[layer]) * 900 / H));
                c = mix(ridge[layer], layer == 2 ? mix(ridge[2], 0, 90) : mix(ridge[layer], sky[3], 90), k);
            }
            // Ordered dither, so the sky has no bands in RGB565.
            int n = bayer[(y & 3) * 4 + (x & 3)] - 8;
            unsigned out = 0;
            for (int s = 0; s < 24; s += 8)
                out |= unsigned(std::clamp(int((c >> s) & 255) + (s == 8 ? n / 4 : n / 2), 0, 255)) << s;
            pixels[y * W + x] = pack(out);
        }
    }
}
