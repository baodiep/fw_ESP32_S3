#pragma once
#include "schedule.h"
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

enum class Voice { Idle, Listening, Waiting, Playing, Failed, TooShort, Offline, Setup, NoAudio };
enum class Page { Home, Menu, Alarm, Options, Alert };
enum class Key {
    None,
    Minus,
    Plus,
    Start,
    Ask,
    Menu,
    Back,
    Save,
    Toggle,
    Less,
    More,
    Alarm1,
    Alarm2,
    Alarm3,
    Options,
    Mon,
    Tue,
    Wed,
    Thu,
    Fri,
    Sat,
    Sun,
    Dismiss
};
struct Screen {
    std::tm now{};
    bool online{}, echo{}, pending{}, noStorage{}, localOnly{}, clockReady{};
    uint8_t ringing{}, missed{};
    int seconds{}, minutes{5}, slot{};
    Voice voice{};
    Page page = Page::Home;
    Saved info{};
    Options choices{};
    Alarm edit{};
    Page visible() const { return ringing || missed ? Page::Alert : page; }
};
inline Key hit(int x, int y, Page page = Page::Home) {
    if (page == Page::Alert)
        return Key::Dismiss;
    if (x < 16 || x >= 464)
        return Key::None;
    if (page == Page::Home) {
        if (y >= 248 && y < 306)
            return x < 333 ? Key::Ask : x >= 345 ? Key::Menu : Key::None;
        if (y < 179 || y >= 233)
            return Key::None;
        if (x < 76)
            return Key::Minus;
        if (x >= 201 && x < 261)
            return Key::Plus;
        if (x >= 275)
            return Key::Start;
        return Key::None;
    }
    if (page == Page::Menu) {
        if (y >= 8 && y < 52 && x < 115)
            return Key::Back;
        if (y >= 61 && y < 301 && (y - 61) % 60 < 52)
            return Key(int(Key::Alarm1) + (y - 61) / 60);
        return Key::None;
    }
    if (y >= 255 && y < 307)
        return x < 231 ? Key::Back : x >= 249 ? Key::Save : Key::None;
    if (page == Page::Alarm) {
        if (y >= 9 && y < 54 && x >= 345)
            return Key::Toggle;
        if (y >= 68 && y < 137) {
            if (x < 72)
                return Key::Minus;
            if (x >= 161 && x < 217)
                return Key::Plus;
            if (x >= 263 && x < 319)
                return Key::Less;
            if (x >= 408)
                return Key::More;
        }
        if (y >= 183 && y < 235)
            return Key(int(Key::Mon) + (x - 16) / 64);
    } else if (page == Page::Options) {
        if (y >= 61 && y < 114)
            return x >= 405 ? Key::Plus : x >= 245 && x < 304 ? Key::Minus : Key::None;
        if (y >= 123 && y < 176)
            return x >= 405 ? Key::More : x >= 245 && x < 304 ? Key::Less : Key::None;
        if (y >= 185 && y < 238 && x >= 245)
            return Key::Toggle;
    }
    return Key::None;
}
// Editing does not touch flash until Save. Only the selected fields are
// copied back so a timer expiry or daily alarm cannot be lost in a dialog.
inline void navigate(Screen &v, Schedule &s, Key key, int64_t ms, int64_t epoch) {
    if (key == Key::None)
        return;
    if (v.page == Page::Home) {
        if (key == Key::Menu)
            v.page = Page::Menu;
        if (key == Key::Start)
            s.toggle(v.minutes, ms, epoch);
        if (!s.data.deadline && (key == Key::Minus || key == Key::Plus))
            v.minutes = std::clamp(v.minutes + (key == Key::Plus ? 1 : -1), 1, 120);
    } else if (v.page == Page::Menu) {
        if (key == Key::Back)
            v.page = Page::Home;
        if (key >= Key::Alarm1 && key <= Key::Alarm3) {
            v.slot = int(key) - int(Key::Alarm1);
            v.edit = s.data.alarms[v.slot];
            v.page = Page::Alarm;
        }
        if (key == Key::Options) {
            v.choices = s.data.options;
            v.page = Page::Options;
        }
    } else if (key == Key::Back)
        v.page = Page::Menu;
    else if (v.page == Page::Alarm) {
        auto &a = v.edit;
        if (key == Key::Toggle)
            a.enabled ^= 1;
        if (key == Key::Minus || key == Key::Plus)
            a.minute = (a.minute + (key == Key::Plus ? 60 : 1380)) % 1440;
        if (key == Key::Less || key == Key::More)
            a.minute = a.minute / 60 * 60 + (a.minute % 60 + (key == Key::More ? 1 : 59)) % 60;
        if (key >= Key::Mon && key <= Key::Sun)
            a.days ^= 1u << (int(key) - int(Key::Mon));
        if (key == Key::Save && a.days) {
            s.setAlarm(v.slot, a, epoch);
            v.page = Page::Menu;
        }
    } else if (v.page == Page::Options) {
        auto &o = v.choices;
        if (key == Key::Minus || key == Key::Plus)
            o.volume = std::clamp(o.volume + (key == Key::Plus ? 5 : -5), 0, 100);
        if (key == Key::Less || key == Key::More)
            o.brightness = std::clamp(o.brightness + (key == Key::More ? 10 : -10), 10, 100);
        if (key == Key::Toggle)
            o.light ^= 1;
        if (key == Key::Save) {
            if (!(o == s.data.options)) {
                s.data.options = o;
                s.dirty = true;
            }
            v.page = Page::Menu;
        }
    }
}
} // namespace desk
