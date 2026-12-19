#pragma once
#include "schedule.h"
#include <algorithm>
#include <cstdint>
#include <cstring>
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
enum class Page { Home, Menu, Alarm, Options, Alert, Wifi, Keys, Update };
// State of the saved network, and the result of the last attempt from the Wi-Fi page.
enum class Link : uint8_t { Off, Connecting, Connected };
enum class Outcome : uint8_t { None, Joining, Joined, WrongPassword, NotFound, Failed };
enum class Action : uint8_t { None, Scan, Join, Check, Install };
// Xiaozhi cloud: activation check, then a WebSocket per question.
enum class Assistant : uint8_t { Off, Checking, NeedCode, Ready, Failed };
struct Talk {
    Assistant status{};
    char code[12]{};    // six digits to enter on xiaozhi.me while NeedCode
    char heard[160]{};  // what the server understood
    char reply[240]{};  // the sentence being spoken
};
// Firmware update: check the release feed and install, or receive a file
// uploaded from a phone on the same Wi-Fi.
enum class Upgrade : uint8_t {
    Idle, Checking, Latest, Available, NoServer, Downloading, Receiving, Done, Failed, BadFile
};
struct UpdateView {
    Upgrade state{};
    uint8_t percent{};
    char running[32]{}, latest[32]{}, address[40]{};
    // Writing has started: leaving the page or starting again must wait.
    bool busy() const {
        return state == Upgrade::Checking || state == Upgrade::Downloading ||
               state == Upgrade::Receiving || state == Upgrade::Done;
    }
};
struct Network {
    char ssid[33]{};
    int8_t rssi{};
    bool secure{};
};
constexpr int networkSlots = 16, wifiRows = 4;
struct WifiView {
    Network list[networkSlots]{};
    int count{}, top{};
    bool scanning{};
    Link link{};
    Outcome outcome{};
    char current[33]{}, target[33]{};
};
// Text typed on the on-screen keyboard. The password is shown in clear text
// unless the user hides it.
struct Entry {
    char text[64]{}, ssid[33]{};
    uint8_t layer{};
    bool hide{}, naming{}, hidden{}, secure{true}, invalid{};
};
// Three rows of ten cells per layer. Row 3 has Shift in cell 0 and Erase in
// cell 9, so its string holds the eight cells in between. Layers 0/1 are
// letters, 2/3 digits and symbols; together they cover printable ASCII.
inline constexpr const char *keyRows[4][3] = {
    {"qwertyuiop", "asdfghjkl-", "zxcvbnm."},
    {"QWERTYUIOP", "ASDFGHJKL-", "ZXCVBNM."},
    {"1234567890", "!@#$%^&*()", "-_=+,?/:"},
    {"[]{}<>|\\~`", ";'\".,!?@#&", "$%^*()_+"}};
constexpr int keyLeft = 5, keyPitch = 47, keyWidth = 43, keyTop = 84, keyStep = 58,
              keyHeight = 52;
inline char keyChar(int layer, int index) {
    int r = index / 10, c = index % 10;
    if (layer < 0 || layer > 3 || r > 2 || (r == 2 && (c == 0 || c == 9)))
        return 0;
    return keyRows[layer][r][r < 2 ? c : c - 1];
}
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
    Dismiss,
    Wifi,
    Rescan,
    Up,
    Down,
    Hidden,
    Net1,
    Net2,
    Net3,
    Net4,
    Shift,
    Mode,
    Erase,
    Space,
    Reveal,
    Connect,
    Protocol,
    Update,
    Check,
    Char0 // Char0 + row * 10 + cell, rows 0-2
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
    WifiView wifi{};
    Entry entry{};
    Action action{};
    Talk talk{};
    UpdateView update{};
    Page visible() const { return ringing || missed ? Page::Alert : page; }
    bool xiaozhi() const { return info.options.protocol == 0; }
    // While Xiaozhi answers, its text covers the timer row on Home.
    bool chatting() const {
        return xiaozhi() && (voice == Voice::Waiting || voice == Voice::Playing) &&
               (talk.heard[0] || talk.reply[0]);
    }
};
inline Key hit(int x, int y, Page page = Page::Home) {
    if (page == Page::Alert)
        return Key::Dismiss;
    if (page == Page::Keys) {
        // The keyboard uses the full width so each key stays finger-sized.
        if (y >= 6 && y < 48)
            return x < 85 ? Key::Back : x >= 396 ? Key::Reveal : Key::None;
        if (y < keyTop || y >= keyTop + 4 * keyStep || x < keyLeft)
            return Key::None;
        int r = (y - keyTop) / keyStep, c = (x - keyLeft) / keyPitch;
        if (c > 9)
            return Key::None;
        if (r == 3)
            return c < 2 ? Key::Mode : c < 7 ? Key::Space : Key::Connect;
        if (r == 2 && c == 0)
            return Key::Shift;
        if (r == 2 && c == 9)
            return Key::Erase;
        return Key(int(Key::Char0) + r * 10 + c);
    }
    if (x < 16 || x >= 464)
        return Key::None;
    if (page == Page::Wifi) {
        if (y >= 8 && y < 52)
            return x < 115 ? Key::Back : x >= 345 ? Key::Rescan : Key::None;
        if (y >= 90 && y < 90 + 44 * wifiRows && (y - 90) % 44 < 40)
            return Key(int(Key::Net1) + (y - 90) / 44);
        if (y >= 270 && y < 312)
            return x < 106 ? Key::Up : x >= 116 && x < 206 ? Key::Down : x >= 216 ? Key::Hidden : Key::None;
        return Key::None;
    }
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
    if (page == Page::Update) {
        if (y >= 8 && y < 52 && x < 115)
            return Key::Back;
        return y >= 128 && y < 180 ? Key::Check : Key::None;
    }
    if (page == Page::Menu) {
        if (y >= 8 && y < 52)
            return x < 115 ? Key::Back : x >= 345 ? Key::Update : Key::None;
        if (y >= 241 && y < 293)
            return x >= 328 ? Key::Wifi : x < 316 ? Key::Options : Key::None;
        if (y >= 61 && y < 241 && (y - 61) % 60 < 52)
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
        // Four rows of 44 px from y = 52: volume, brightness, theme, assistant.
        if (y < 52 || y >= 52 + 4 * 48 || (y - 52) % 48 >= 44)
            return Key::None;
        int r = (y - 52) / 48;
        if (r == 0)
            return x >= 405 ? Key::Plus : x >= 245 && x < 304 ? Key::Minus : Key::None;
        if (r == 1)
            return x >= 405 ? Key::More : x >= 245 && x < 304 ? Key::Less : Key::None;
        if (x >= 245)
            return r == 2 ? Key::Toggle : Key::Protocol;
    }
    return Key::None;
}
// Editing does not touch flash until Save. Only the selected fields are
// copied back so a timer expiry or daily alarm cannot be lost in a dialog.
inline void navigate(Screen &v, Schedule &s, Key key, int64_t ms, int64_t epoch) {
    if (key == Key::None)
        return;
    if (v.page == Page::Home) {
        if (v.chatting() && key != Key::Menu)
            return; // the timer buttons are hidden under the answer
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
        if (key == Key::Update) {
            v.page = Page::Update;
            if (!v.update.busy())
                v.action = Action::Check;
        }
        if (key == Key::Wifi) {
            v.wifi.top = 0;
            v.page = Page::Wifi;
            v.action = Action::Scan;
        }
    } else if (v.page == Page::Update) {
        if (v.update.busy())
            return; // the new firmware is being written
        if (key == Key::Back)
            v.page = Page::Menu;
        if (key == Key::Check)
            v.action = v.update.state == Upgrade::Available ? Action::Install : Action::Check;
    } else if (v.page == Page::Wifi) {
        auto &w = v.wifi;
        if (key == Key::Back)
            v.page = Page::Menu;
        if (key == Key::Rescan)
            v.action = Action::Scan;
        if (key == Key::Up)
            w.top = std::max(0, w.top - wifiRows);
        if (key == Key::Down && w.top + wifiRows < w.count)
            w.top += wifiRows;
        if (key >= Key::Net1 && key <= Key::Net4) {
            int i = w.top + int(key) - int(Key::Net1);
            if (i < w.count) {
                v.entry = Entry{};
                strncpy(v.entry.ssid, w.list[i].ssid, sizeof v.entry.ssid - 1);
                v.entry.secure = w.list[i].secure;
                if (v.entry.secure)
                    v.page = Page::Keys;
                else
                    v.action = Action::Join;
            }
        }
        if (key == Key::Hidden) {
            v.entry = Entry{};
            v.entry.naming = v.entry.hidden = true;
            v.page = Page::Keys;
        }
    } else if (v.page == Page::Keys) {
        auto &e = v.entry;
        size_t n = strlen(e.text), cap = e.naming ? 32 : 63;
        e.invalid = false;
        char c = key == Key::Space ? ' ' : key >= Key::Char0 ? keyChar(e.layer, int(key) - int(Key::Char0)) : 0;
        if (c && n < cap)
            e.text[n] = c;
        if (key == Key::Erase && n)
            e.text[n - 1] = 0;
        if (key == Key::Shift)
            e.layer ^= 1;
        if (key == Key::Mode)
            e.layer = e.layer < 2 ? 2 : 0;
        if (key == Key::Reveal)
            e.hide = !e.hide;
        if (key == Key::Back) {
            e = Entry{};
            v.page = Page::Wifi;
        }
        if (key == Key::Connect) {
            if (e.naming) {
                // A hidden network: the name comes first, then the password.
                if (n) {
                    memcpy(e.ssid, e.text, n + 1);
                    memset(e.text, 0, sizeof e.text);
                    e.naming = false;
                    e.layer = 0;
                } else
                    e.invalid = true;
            } else if ((n >= 8 && n <= 63) || (!n && (!e.secure || e.hidden))) {
                v.action = Action::Join;
                v.page = Page::Wifi;
            } else
                e.invalid = true;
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
        if (key == Key::Protocol)
            o.protocol ^= 1;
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
