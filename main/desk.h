#pragma once
#include "ai.h"
#include "schedule.h"
#include "games.h"
#include "info.h"
#include "stations.h"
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
enum class Page : uint8_t { Home, Talk, Timer, Alarms, Alarm, Calendar, Settings, Display, Wifi, Keys,
                            Update, Radio, Merge, Shikaku, Rest, About, Sheet, Alert, Saver,
                            Api, Voices, Weather, Cities, Money, Kinds, Calc };
// State of the saved network, and the result of the last attempt from the Wi-Fi page.
enum class Link : uint8_t { Off, Connecting, Connected };
enum class Outcome : uint8_t { None, Joining, Joined, WrongPassword, NotFound, Failed };
enum class Action : uint8_t { None, Scan, Join, Check, Install, Set, Probe, Forget, Web, Sample, Fetch };
// Xiaozhi cloud: activation check, then a WebSocket per question.
enum class Assistant : uint8_t { Off, Checking, NeedCode, Ready, Failed };
struct Talk {
    Assistant status{};
    char code[12]{};    // six digits to enter on xiaozhi.me while NeedCode
    char heard[160]{};  // what the server understood
    char reply[480]{};  // the sentence being spoken, or the whole answer
    uint8_t turns{};    // exchanges remembered, with the custom API
};
// Settings of the custom API. Keys show only their last characters.
struct ApiView {
    char value[ai::fields][192]{};
    char address[40]{}, code[8]{}; // the page for a phone, while it is open
    char note[200]{};              // result of the last try
    bool ready{}, busy{}, good{};
    bool web{}; // may search the web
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
enum class Tune : uint8_t { Off, Connecting, Playing, Retrying, NoMemory };
struct RadioView {
    int station = -1;
    Tune state{};
};
// Saved apart from the schedule so older firmware still reads that record.
struct Extras {
    uint8_t version = 1, rest = 2;
    uint8_t turn = 0; // quarter turns: 0 and 2 landscape, 1 and 3 portrait
    uint8_t reserved = 0;
    uint32_t best = 0; // highest score in 2048
    bool valid() const { return version == 1 && rest < 5 && turn < 4; }
};
constexpr int restMinutes[5] = {0, 1, 5, 10, 30};
struct Network {
    char ssid[33]{};
    int8_t rssi{};
    bool secure{};
};
constexpr int networkSlots = 16;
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
    char text[256]{}, ssid[33]{};
    int8_t field = -1; // an ai::Field, or -1 for a Wi-Fi network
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
inline char keyChar(int layer, int index) {
    int r = index / 10, c = index % 10;
    if (layer < 0 || layer > 3 || r > 2 || (r == 2 && (c == 0 || c == 9)))
        return 0;
    return keyRows[layer][r][r < 2 ? c : c - 1];
}
enum class Key : uint16_t {
    None,
    Back,
    Home, // the swipe up from the bottom edge
    Ask,
    Minus,
    Plus,
    Less,
    More,
    Volume, // sliders
    Light,
    Start,
    Save,
    Theme,
    Turn,
    Protocol,
    Probe,
    Web,
    Sample,
    Forget,
    RestNow,
    Tune,
    Prev,
    Next,
    Today,
    Rescan,
    Up,
    Down,
    Hidden,
    Shift,
    Mode,
    Erase,
    Space,
    Reveal,
    Connect,
    Check,
    Stop,
    New,
    Undo,
    Clear,
    Level,
    More10, // ten times the amount
    Convert, // one unit of each, or an amount of the base
    Fetch,
    Choose, // another city, or other kinds of money
    SlideLeft, // same order as games::Way
    SlideRight,
    SlideUp,
    SlideDown,
    Open0,               // Open0 + Page
    Preset0 = Open0 + 32, // presetMinutes
    Edit0 = Preset0 + 5,  // alarms
    Switch0 = Edit0 + slots,
    Day0 = Switch0 + slots, // Monday first
    Net0 = Day0 + 7,
    Char0 = Net0 + 8,      // Char0 + row * 10 + cell, rows 0-2
    Station0 = Char0 + 30, // stations.h
    City0 = Station0 + stationCount, // info::cities
    Kind0 = City0 + info::cityCount, // info::kinds
    Row0 = Kind0 + info::kindCount,  // prices shown
    Calc0 = Row0 + info::shownMost,  // calc::keys
    Rest0 = Calc0 + calc::keyCount,  // restMinutes
    Field0 = Rest0 + 5,  // ai::Field
    Voice0 = Field0 + ai::fields // ai::presets
};
// Where a setting of the custom API is typed from.
constexpr Page fieldPage(int field) {
    return field == ai::Voice || field == ai::Tts ? Page::Voices : Page::Api;
}
constexpr int presetMinutes[5] = {1, 5, 15, 30, 60};
constexpr Key plus(Key base, int n) {
    return Key(int(base) + n);
}
constexpr Key launch(Page p) {
    return plus(Key::Open0, int(p));
}
// The index of `key` in the group of `count` keys at `base`, or -1.
constexpr int within(Key key, Key base, int count) {
    int n = int(key) - int(base);
    return n >= 0 && n < count ? n : -1;
}
constexpr bool repeats(Key k) {
    return k == Key::Minus || k == Key::Plus || k == Key::Less || k == Key::More;
}
constexpr bool slides(Key k) {
    return k == Key::Volume || k == Key::Light;
}
constexpr int homePages = 2; // the clock, then the apps
struct Screen {
    std::tm now{};
    bool online{}, echo{}, pending{}, noStorage{}, localOnly{}, clockReady{};
    uint8_t ringing{}, missed{};
    int seconds{}, minutes{5}, slot{};
    Voice voice{};
    Page page = Page::Home, from = Page::Home; // `from` is where Back leads
    uint8_t home{};                            // 0 to homePages - 1
    bool sheet{};                              // the control centre is open
    Key pressed{};
    int month{};       // calendar page, months from now
    int64_t nextAlarm{};
    int freeKb{}, upMinutes{}, fps{}; // shown on the About page
    Saved info{};
    Alarm edit{};
    WifiView wifi{};
    Entry entry{};
    Action action{};
    Talk talk{};
    ApiView api{};
    UpdateView update{};
    RadioView radio{};
    int tuned = -1, favourite = 0; // the station wanted (-1 for none) and the last one
    Extras extras{};
    bool extrasDirty{}, resting{};
    bool sure{}; // "new game" was tapped once during a game
    uint32_t seed = 1;
    games::Merge merge{};
    games::Shikaku shikaku{};
    calc::Calculator calc{};
    info::Picks picks{};
    bool picksDirty{};
    info::Weather weather{};
    info::Money money{};
    double amount = 1; // of the base
    bool converting{};
    bool full{};       // a tap on a kind was refused
    bool portrait() const { return extras.turn & 1; }
    int width() const { return portrait() ? 320 : 480; }
    int height() const { return portrait() ? 480 : 320; }
    int wifiRows() const { return portrait() ? 7 : 4; }
    Page visible() const {
        return ringing || missed ? Page::Alert : resting ? Page::Saver : sheet ? Page::Sheet : page;
    }
    bool xiaozhi() const { return info.options.protocol == 0; }
};
// The merge board, shared by drawing and by swipes over it.
struct Board {
    int x, y, dx, dy;
    bool has(int px, int py) const {
        return px >= x && py >= y && px < x + dx * games::Merge::cols && py < y + dy * games::Merge::rows;
    }
};
inline Board mergeBoard(const Screen &v) {
    return v.portrait() ? Board{7, 66, 62, 76} : Board{8, 8, 70, 76};
}
// The Shikaku square: cells of `size` pixels.
struct Square {
    int x, y, size, n;
    bool has(int px, int py) const { return px >= x && py >= y && px < x + size * n && py < y + size * n; }
};
inline Square shikakuBoard(const Screen &v) {
    const int n = v.shikaku.n, size = 304 / n;
    return v.portrait() ? Square{(320 - size * n) / 2, 62, size, n} : Square{8, (320 - size * n) / 2, size, n};
}
inline int weekday(int y, int m, int d) { // 0 is Monday
    return (dayNumber(y, m, d) + 1) % 7;
}
inline int monthDays(int y, int m) {
    return m == 12 ? 31 : dayNumber(y, m + 1, 1) - dayNumber(y, m, 1);
}
// The month on the calendar page.
inline void shownMonth(const Screen &v, int &y, int &m) {
    int n = (v.now.tm_year + 1900) * 12 + v.now.tm_mon + v.month;
    y = n / 12, m = n % 12 + 1;
}
// Saves a merge record. Written to flash when a game ends or is left, not on
// every move.
inline void keepBest(Screen &v) {
    if (v.merge.score > v.extras.best) {
        v.extras.best = v.merge.score;
        v.extrasDirty = true;
    }
}
inline void enter(Screen &v, Page p) {
    v.from = !v.sheet && (v.page == Page::Settings || (v.page == Page::Talk && p == Page::Api)) ? v.page
                                                                                             : Page::Home;
    v.sheet = false;
    v.page = p;
    if (p == Page::Wifi) {
        v.wifi.top = 0;
        v.action = Action::Scan;
    }
    if (p == Page::Update && !v.update.busy())
        v.action = Action::Check;
    if (p == Page::Calendar)
        v.month = 0;
    if (p == Page::Merge && !v.merge.started)
        v.merge.begin(v.seed);
    if (p == Page::Shikaku && !v.shikaku.started)
        v.shikaku.begin(v.seed);
}
// Editing an alarm does not touch flash until Save. Only that alarm is copied
// back so a timer expiry or daily alarm cannot be lost in a dialog.
inline void navigate(Screen &v, Schedule &s, Key key, int64_t ms, int64_t epoch) {
    if (key == Key::None)
        return;
    const bool sure = v.sure;
    v.sure = false;
    auto &o = s.data.options;
    // Shared by several pages and by the control centre.
    if (key == Key::Theme || key == Key::Protocol) {
        (key == Key::Theme ? o.light : o.protocol) ^= 1;
        s.dirty = true;
        return;
    }
    if (key == Key::Turn) {
        v.extras.turn = uint8_t((v.extras.turn + 1) % 4);
        v.extrasDirty = true;
        return;
    }
    if (key == Key::Forget) {
        v.action = Action::Forget;
        return;
    }
    if (key == Key::RestNow) {
        v.sheet = false;
        v.resting = true;
        return;
    }
    if (key == Key::Tune) {
        v.tuned = v.tuned >= 0 ? -1 : v.favourite;
        return;
    }
    if (v.page == Page::Update && v.update.busy())
        return; // the new firmware is being written
    if (int n = within(key, Key::Open0, 32); n >= 0) {
        if (v.page == Page::Merge)
            keepBest(v);
        v.entry = Entry{};
        enter(v, Page(n));
        return;
    }
    if (key == Key::Home) {
        if (v.page == Page::Merge)
            keepBest(v);
        v.entry = Entry{};
        v.sheet = false;
        v.page = Page::Home;
        return;
    }
    if (v.sheet) {
        if (key == Key::Back)
            v.sheet = false;
        return;
    }
    if (key == Key::Back && (v.page == Page::Voices || v.page == Page::Cities || v.page == Page::Kinds)) {
        // These still know where they lead.
        v.page = v.page == Page::Voices ? Page::Api : v.page == Page::Cities ? Page::Weather : Page::Money;
        return;
    }
    if (key == Key::Back && v.page != Page::Keys) {
        if (v.page == Page::Merge)
            keepBest(v);
        v.page = v.page == Page::Alarm ? Page::Alarms : v.from;
        v.from = Page::Home;
        return;
    }
    switch (v.page) {
    case Page::Timer:
        if (key == Key::Start)
            s.toggle(v.minutes, ms, epoch);
        else if (!s.data.deadline) {
            if (key == Key::Minus || key == Key::Plus)
                v.minutes = std::clamp(v.minutes + (key == Key::Plus ? 1 : -1), 1, 120);
            if (int i = within(key, Key::Preset0, 5); i >= 0)
                v.minutes = presetMinutes[i];
        }
        break;
    case Page::Alarms:
        if (int i = within(key, Key::Edit0, slots); i >= 0) {
            v.slot = i;
            v.edit = s.data.alarms[i];
            v.page = Page::Alarm;
        }
        if (int i = within(key, Key::Switch0, slots); i >= 0) {
            auto a = s.data.alarms[i];
            a.enabled ^= 1;
            s.setAlarm(i, a, epoch);
        }
        break;
    case Page::Alarm: {
        auto &a = v.edit;
        if (key == Key::Minus || key == Key::Plus)
            a.minute = (a.minute + (key == Key::Plus ? 60 : 1380)) % 1440;
        if (key == Key::Less || key == Key::More)
            a.minute = a.minute / 60 * 60 + (a.minute % 60 + (key == Key::More ? 1 : 59)) % 60;
        if (int i = within(key, Key::Day0, 7); i >= 0)
            a.days ^= 1u << i;
        if (key == Key::Save && a.days) {
            a.enabled = 1;
            s.setAlarm(v.slot, a, epoch);
            v.page = Page::Alarms;
        }
        break;
    }
    case Page::Calendar: {
        if (key == Key::Today)
            v.month = 0;
        int was = v.month, y, m;
        if (key == Key::Prev || key == Key::Next)
            v.month += key == Key::Next ? 1 : -1;
        shownMonth(v, y, m);
        if (y < 2024 || y > 2099) // the lunar table
            v.month = was;
        break;
    }
    case Page::Radio:
        if (key == Key::Stop)
            v.tuned = -1;
        if (int i = within(key, Key::Station0, stationCount); i >= 0) {
            v.tuned = v.tuned == i ? -1 : i;
            v.favourite = i;
        }
        break;
    case Page::Merge: {
        auto &m = v.merge;
        if (int i = within(key, Key::SlideLeft, 4); i >= 0)
            m.move(games::Way(i), v.seed);
        if (key == Key::Undo)
            m.undo();
        if (m.over || key == Key::New)
            keepBest(v);
        if (key == Key::New) {
            if (m.over || !m.score || sure)
                m.begin(v.seed);
            else
                v.sure = true;
        }
        break;
    }
    case Page::Shikaku: {
        auto &g = v.shikaku;
        if (key == Key::Level) {
            g.level = uint8_t((g.level + 1) % games::Shikaku::levels);
            if (!g.count || g.solved)
                g.begin(v.seed); // otherwise it is for the next one
        }
        if (key == Key::Clear)
            g.clear();
        if (key == Key::New) {
            if (g.solved || !g.count || sure)
                g.begin(v.seed);
            else
                v.sure = true;
        }
        break;
    }
    case Page::Weather:
        if (key == Key::Choose)
            v.page = Page::Cities;
        if (key == Key::Fetch)
            v.action = Action::Fetch;
        break;
    case Page::Cities:
        if (int i = within(key, Key::City0, info::cityCount); i >= 0) {
            v.picksDirty = v.picksDirty || v.picks.city != i;
            v.picks.city = uint8_t(i);
            v.page = Page::Weather;
        }
        break;
    case Page::Money:
        if (key == Key::Choose)
            v.page = Page::Kinds, v.full = false;
        if (key == Key::Fetch)
            v.action = Action::Fetch;
        if (key == Key::Convert)
            v.converting = !v.converting;
        if (key == Key::More10)
            v.amount = v.amount >= 1e9 ? 1 : v.amount * 10;
        if (int row = within(key, Key::Row0, info::shownMost); row >= 0)
            if (int i = v.picks.at(row); i >= 0 && i != v.picks.base) {
                v.picks.base = uint8_t(i);
                v.amount = info::kinds[i].amount;
                v.picksDirty = true;
            }
        break;
    case Page::Kinds:
        if (int i = within(key, Key::Kind0, info::kindCount); i >= 0) {
            const int base = v.picks.base;
            v.full = !v.picks.toggle(i);
            v.picksDirty = v.picksDirty || !v.full;
            if (v.picks.base != base)
                v.amount = info::kinds[v.picks.base].amount;
        }
        break;
    case Page::Calc:
        if (int i = within(key, Key::Calc0, calc::keyCount); i >= 0)
            v.calc.press(calc::keys[i]);
        break;
    case Page::Rest:
        if (int i = within(key, Key::Rest0, 5); i >= 0 && v.extras.rest != i) {
            v.extras.rest = uint8_t(i);
            v.extrasDirty = true;
        }
        break;
    case Page::Update:
        if (key == Key::Check)
            v.action = v.update.state == Upgrade::Available ? Action::Install : Action::Check;
        break;
    case Page::Wifi: {
        auto &w = v.wifi;
        const int rows = v.wifiRows();
        if (key == Key::Rescan)
            v.action = Action::Scan;
        if (key == Key::Up)
            w.top = std::max(0, w.top - rows);
        if (key == Key::Down && w.top + rows < w.count)
            w.top += rows;
        if (int n = within(key, Key::Net0, rows); n >= 0 && w.top + n < w.count) {
            const auto &net = w.list[w.top + n];
            v.entry = Entry{};
            strncpy(v.entry.ssid, net.ssid, sizeof v.entry.ssid - 1);
            v.entry.secure = net.secure;
            if (v.entry.secure)
                v.page = Page::Keys;
            else
                v.action = Action::Join;
        }
        if (key == Key::Hidden) {
            v.entry = Entry{};
            v.entry.naming = v.entry.hidden = true;
            v.page = Page::Keys;
        }
        break;
    }
    case Page::Api:
    case Page::Voices:
        if (key == Key::Probe)
            v.action = Action::Probe;
        if (key == Key::Web)
            v.action = Action::Web;
        if (key == Key::Sample)
            v.action = Action::Sample;
        if (int i = within(key, Key::Voice0, ai::presetCount); i >= 0) {
            v.entry = Entry{};
            v.entry.field = ai::Tts;
            strcpy(v.entry.text, ai::presets[i].model);
            v.action = Action::Set;
        }
        if (v.page == Page::Api && key == plus(Key::Field0, ai::Tts)) {
            v.page = Page::Voices;
            break;
        }
        if (int i = within(key, Key::Field0, ai::fields); i >= 0) {
            v.entry = Entry{};
            v.entry.field = int8_t(i);
            // A saved key is not shown again; it is replaced as a whole.
            if (!ai::secret(i))
                strncpy(v.entry.text, v.api.value[i], sizeof v.entry.text - 1);
            if (ai::isUrl(i) && !v.entry.text[0])
                strcpy(v.entry.text, "https://");
            v.page = Page::Keys;
        }
        break;
    case Page::Keys: {
        auto &e = v.entry;
        size_t n = strlen(e.text), cap = e.field >= 0 ? ai::room[e.field] : e.naming ? 32 : 63;
        e.invalid = false;
        int i = within(key, Key::Char0, 30);
        char c = key == Key::Space ? ' ' : i >= 0 ? keyChar(e.layer, i) : 0;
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
            v.page = e.field >= 0 ? fieldPage(e.field) : Page::Wifi;
            e = Entry{};
        } else if (key == Key::Connect && e.field >= 0) {
            ai::Config check;
            e.invalid = !ai::assign(check, e.field, e.text);
            if (!e.invalid) {
                v.action = Action::Set; // main.cpp clears the entry
                v.page = fieldPage(e.field);
            }
        } else if (key == Key::Connect) {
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
        break;
    }
    default:
        break;
    }
}
} // namespace desk
