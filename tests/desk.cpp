#include "panel.h"
#include "ui.h"
#include <vector>
#include <cassert>
#include <cstdio>
#include <cstring>
using namespace desk;
int main() {
    auto check = [](int date, int y, int m, int d, bool leap = false) {
        auto l = lunar(date / 10000, date / 100 % 100, date % 100);
        assert(l.year == y && l.month == m && l.day == d && l.leap == leap);
    };
    check(20240210, 2024, 1, 1);
    check(20240917, 2024, 8, 15);
    check(20250128, 2024, 12, 29);
    check(20250725, 2025, 6, 1, true);
    check(20260217, 2026, 1, 1);
    check(20260925, 2026, 8, 15);
    check(20261213, 2026, 11, 5);
    check(20270206, 2027, 1, 1);
    check(20340120, 2033, 12, 1);
    for (unsigned i = 1; i < sizeof(months) / sizeof(Month); i++) {
        auto a = months[i - 1], b = months[i];
        auto number = [](int n) { return dayNumber(n / 10000, n / 100 % 100, n % 100); };
        int gap = number(b.date) - number(a.date);
        assert(gap == 29 || gap == 30);
        assert(b.month == (b.leap ? a.month : a.month % 12 + 1));
    }
    for (int y = 2024; y < 2100; y += 5)
        assert(monthDays(y, 2) == (y % 4 ? 28 : 29) && monthDays(y, 12) == 31 && monthDays(y, 4) == 30);
    assert(weekday(2026, 12, 25) == 4 && weekday(2024, 2, 29) == 3 && weekday(2027, 2, 6) == 5);
    // Each of the four turns covers the panel exactly once, and a finger on a
    // panel pixel lands on the picture pixel shown there.
    static uint16_t panel[320 * 480], src[fnk::count], dst[fnk::count];
    for (int turn = 0; turn < 4; turn++) {
        const int W = turn & 1 ? 320 : 480, H = 800 - W;
        std::vector<int> shown(320 * 480, -1);
        for (int y = 0; y < H; y += fnk::rows(turn)) {
            for (int i = 0; i < fnk::count; i++)
                src[i] = uint16_t(i);
            fnk::rotate(turn, src, dst);
            auto w = fnk::window(turn, y);
            int i = 0;
            for (int py = w.y0; py <= w.y1; py++)
                for (int px = w.x0; px <= w.x1; px++) {
                    assert(px >= 0 && px < 320 && py >= 0 && py < 480 && shown[py * 320 + px] < 0);
                    shown[py * 320 + px] = y * W + dst[i++];
                }
            assert(i == fnk::count);
        }
        for (int py = 0; py < 480; py++)
            for (int px = 0; px < 320; px++) {
                uint8_t packet[14] = {0};
                packet[7] = 0x80 | (px >> 8), packet[8] = px & 255;
                packet[9] = py >> 8, packet[10] = py & 255;
                int a, b, x, y;
                assert(!fnk::locate(packet, 1, a, b) && fnk::locate(packet, 2, a, b));
                fnk::place(turn, a, b, x, y);
                assert(shown[py * 320 + px] == y * W + x);
            }
    }
    (void)panel;
    // Every printable ASCII character can be typed on some layer.
    for (int ch = 33; ch < 127; ch++) {
        bool found = false;
        for (int l = 0; l < 4; l++)
            for (int i = 0; i < 30; i++)
                found |= keyChar(l, i) == ch;
        assert(found);
    }
    // Pick a network, type a password with symbols and spaces, then connect.
    Screen v{};
    Schedule sch{};
    navigate(v, sch, launch(Page::Wifi), 0, 0);
    assert(v.page == Page::Wifi && v.action == Action::Scan);
    v.action = Action::None;
    v.wifi.count = 1;
    strcpy(v.wifi.list[0].ssid, "Nha Tang 2");
    v.wifi.list[0].secure = true;
    navigate(v, sch, Key::Net0, 0, 0);
    assert(v.page == Page::Keys && !strcmp(v.entry.ssid, "Nha Tang 2") && !v.entry.hide);
    auto type = [&](const char *text) {
        for (; *text; text++) {
            if (*text == ' ') {
                navigate(v, sch, Key::Space, 0, 0);
                continue;
            }
            bool done = false;
            for (int l = 0; l < 4 && !done; l++)
                for (int i = 0; i < 30 && !done; i++)
                    if (keyChar(l, i) == *text) {
                        v.entry.layer = uint8_t(l);
                        navigate(v, sch, plus(Key::Char0, i), 0, 0);
                        done = true;
                    }
            assert(done);
        }
    };
    type("Ab1!xyz");
    navigate(v, sch, Key::Connect, 0, 0);
    assert(v.entry.invalid && v.page == Page::Keys); // 7 characters is too short
    navigate(v, sch, Key::Erase, 0, 0);
    type("z \"~\\`{}");
    assert(!strcmp(v.entry.text, "Ab1!xyz \"~\\`{}"));
    navigate(v, sch, Key::Reveal, 0, 0);
    assert(v.entry.hide);
    navigate(v, sch, Key::Connect, 0, 0);
    assert(v.page == Page::Wifi && v.action == Action::Join && !strcmp(v.entry.ssid, "Nha Tang 2"));
    // A hidden network asks for its name first and accepts an empty password.
    v.action = Action::None;
    navigate(v, sch, Key::Hidden, 0, 0);
    assert(v.page == Page::Keys && v.entry.naming);
    navigate(v, sch, Key::Connect, 0, 0);
    assert(v.entry.invalid);
    type("An");
    navigate(v, sch, Key::Connect, 0, 0);
    assert(!v.entry.naming && !strcmp(v.entry.ssid, "An") && !v.entry.text[0]);
    navigate(v, sch, Key::Connect, 0, 0);
    assert(v.action == Action::Join);
    // Leaving the keyboard forgets the password.
    v.page = Page::Keys;
    strcpy(v.entry.text, "secret");
    navigate(v, sch, Key::Home, 0, 0);
    assert(v.page == Page::Home && !v.entry.text[0]);
    // Settings apply at once. Xiaozhi is the default, including records saved
    // before the field existed (it was a zero byte).
    assert(Options{}.protocol == 0 && Saved{}.valid());
    Screen o{};
    Schedule os{};
    navigate(o, os, launch(Page::Settings), 0, 0);
    navigate(o, os, Key::Protocol, 0, 0);
    assert(os.data.options.protocol == 1 && os.dirty && os.data.valid());
    Saved bad = os.data;
    bad.options.protocol = 2;
    assert(!bad.valid());
    // Back returns to Settings only for pages opened there.
    navigate(o, os, launch(Page::Rest), 0, 0);
    navigate(o, os, Key::Back, 0, 0);
    assert(o.page == Page::Settings);
    navigate(o, os, Key::Back, 0, 0);
    navigate(o, os, launch(Page::Rest), 0, 0);
    navigate(o, os, Key::Back, 0, 0);
    assert(o.page == Page::Home);
    // Turning the screen is saved in a byte older firmware left at zero.
    for (int i = 1; i <= 4; i++) {
        navigate(o, os, Key::Turn, 0, 0);
        assert(o.extras.turn == i % 4 && o.extras.valid() && o.extrasDirty);
    }
    static_assert(sizeof(Extras) == 8);
    // Timer: presets, limits, start and cancel.
    navigate(o, os, launch(Page::Timer), 0, 0);
    navigate(o, os, plus(Key::Preset0, 4), 0, 0);
    assert(o.minutes == 60);
    for (int i = 0; i < 99; i++)
        navigate(o, os, Key::Plus, 0, 0);
    assert(o.minutes == 120);
    navigate(o, os, Key::Start, 0, 0);
    navigate(o, os, Key::Minus, 0, 0);
    assert(o.minutes == 120 && os.data.deadline == -1);
    navigate(o, os, Key::Start, 0, 0);
    assert(!os.data.deadline);
    // Alarms: the switch works in the list; saving an edit turns it on.
    navigate(o, os, launch(Page::Alarms), 0, 0);
    navigate(o, os, plus(Key::Switch0, 1), 0, 0);
    assert(os.data.alarms[1].enabled);
    navigate(o, os, plus(Key::Switch0, 1), 0, 0);
    assert(!os.data.alarms[1].enabled);
    navigate(o, os, plus(Key::Edit0, 2), 0, 0);
    navigate(o, os, Key::Less, 0, 0);
    for (int i = 0; i < 7; i++)
        navigate(o, os, plus(Key::Day0, i), 0, 0);
    navigate(o, os, Key::Save, 0, 0);
    assert(o.page == Page::Alarm); // no day chosen
    navigate(o, os, plus(Key::Day0, 6), 0, 0);
    navigate(o, os, Key::Save, 0, 0);
    assert(o.page == Page::Alarms && os.data.alarms[2].enabled && os.data.alarms[2].days == 64 &&
           os.data.alarms[2].minute == 18 * 60 + 59);
    // The calendar stays inside the lunar table.
    o.now.tm_year = 126, o.now.tm_mon = 11, o.now.tm_mday = 25;
    navigate(o, os, launch(Page::Calendar), 0, 0);
    int y, m;
    navigate(o, os, Key::Next, 0, 0);
    shownMonth(o, y, m);
    assert(y == 2027 && m == 1);
    for (int i = 0; i < 100; i++)
        navigate(o, os, Key::Prev, 0, 0);
    shownMonth(o, y, m);
    assert(y == 2024 && m == 1);
    navigate(o, os, Key::Today, 0, 0);
    assert(!o.month);
    // Radio from the control centre plays the last station again.
    navigate(o, os, launch(Page::Radio), 0, 0);
    navigate(o, os, plus(Key::Station0, 5), 0, 0);
    o.sheet = true;
    navigate(o, os, Key::Tune, 0, 0);
    assert(o.tuned == -1 && o.sheet);
    navigate(o, os, Key::Tune, 0, 0);
    assert(o.tuned == 5);
    navigate(o, os, launch(Page::Settings), 0, 0);
    assert(!o.sheet && o.page == Page::Settings && o.from == Page::Home);
    // Leaving a merge game by any way keeps the record.
    navigate(o, os, launch(Page::Merge), 0, 0);
    o.merge.score = 77;
    navigate(o, os, Key::Home, 0, 0);
    assert(o.extras.best == 77);
    // Update page: checks at once; the big button installs once a newer
    // version is known; nothing else works while the firmware is written.
    Screen u{};
    Schedule us{};
    navigate(u, us, launch(Page::Update), 0, 0);
    assert(u.page == Page::Update && u.action == Action::Check);
    u.action = Action::None;
    u.update.state = Upgrade::Available;
    navigate(u, us, Key::Check, 0, 0);
    assert(u.action == Action::Install);
    u.action = Action::None;
    u.update.state = Upgrade::Downloading;
    for (Key key : {Key::Back, Key::Check, Key::Home, launch(Page::Radio)})
        navigate(u, us, key, 0, 0);
    assert(u.page == Page::Update && u.action == Action::None);
    u.update.state = Upgrade::Failed;
    navigate(u, us, Key::Check, 0, 0);
    assert(u.action == Action::Check);
    navigate(u, us, Key::Back, 0, 0);
    assert(u.page == Page::Home);
    puts("Calendar, timer, touch, Wi-Fi keyboard, settings and update tests passed");
}
