#pragma once
#include <algorithm>
#include <cstdint>
#include <ctime>

namespace desk {
struct Month {
    int date;
    uint16_t year;
    uint8_t month, leap;
};
struct Lunar {
    int year{}, month{}, day{};
    bool leap{};
};
inline constexpr Month months[] = {
#include "months.inc"
};
inline int dayNumber(int y, int m, int d) {
    if (m <= 2) {
        --y;
        m += 12;
    }
    return 365 * y + y / 4 - y / 100 + y / 400 + (153 * (m - 3) + 2) / 5 + d;
}
inline Lunar lunar(int y, int m, int d) {
    int date = y * 10000 + m * 100 + d;
    auto it = std::upper_bound(months, months + sizeof(months) / sizeof(Month), date,
                               [](int a, const Month &b) { return a < b.date; });
    if (it == months || y > 2099)
        return {};
    int start = (--it)->date;
    int day = 1 + dayNumber(y, m, d) - dayNumber(start / 10000, start / 100 % 100, start % 100);
    if (day > 30)
        return {};
    return {it->year, it->month, day, it->leap != 0};
}

struct Timer {
    int64_t deadline = 0;
    bool ringing = false;
    void set(int64_t ms, unsigned seconds) {
        ringing = false;
        deadline = seconds ? ms + int64_t(seconds) * 1000 : 0;
    }
    int remaining(int64_t ms) const { return deadline > ms ? int((deadline - ms + 999) / 1000) : 0; }
    bool tick(int64_t ms) {
        if (!deadline || ms < deadline)
            return false;
        deadline = 0;
        ringing = true;
        return true;
    }
};

enum class Voice { Idle, Listening, Waiting, Playing, Failed, TooShort, Offline, Setup, NoAudio };
struct Screen {
    std::tm now{};
    bool online{}, ringing{}, echo{};
    int seconds{}, minutes{5};
    Voice voice{};
};
enum class Key { None, Minus, Plus, Start, Ask };
inline Key hit(int x, int y) {
    if (y >= 248 && y < 306 && x >= 16 && x < 464)
        return Key::Ask;
    if (y < 179 || y >= 233)
        return Key::None;
    if (x >= 16 && x < 76)
        return Key::Minus;
    if (x >= 201 && x < 261)
        return Key::Plus;
    if (x >= 275 && x < 464)
        return Key::Start;
    return Key::None;
}
} // namespace desk
