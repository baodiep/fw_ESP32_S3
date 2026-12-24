#include "panel.h"
#include "desk.h"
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
    assert(hit(32, 190) == Key::Minus && hit(180, 215) == Key::Plus);
    assert(hit(270, 219) == Key::Start && hit(400, 219) == Key::Apps && hit(280, 280) == Key::Ask && hit(0, 0) == Key::None);
    uint16_t src[fnk::count], dst[fnk::count];
    for (int i = 0; i < fnk::count; i++)
        src[i] = i;
    fnk::rotate(src, dst);
    for (int i = 0; i < fnk::count; i++)
        assert(dst[i] == (fnk::rows - 1 - i % fnk::rows) * 480 + i / fnk::rows);
    // Transform every physical pixel back into a logical key.
    for (int x = 0; x < 480; x++)
        for (int y = 0; y < 320; y++) {
            int raw = 319 - y;
            uint8_t packet[14] = {0};
            packet[7] = 0x80 | (raw >> 8);
            packet[8] = raw & 255;
            packet[9] = x >> 8;
            packet[10] = x & 255;
            assert(fnk::decode(packet, 2) == hit(x, y));
            assert(fnk::decode(packet, 1) == Key::None);
        }
    // Settings menu keeps its alarm rows and gains a Wi-Fi button.
    assert(hit(100, 80, Page::Menu) == Key::Alarm1 && hit(100, 200, Page::Menu) == Key::Alarm3);
    assert(hit(100, 260, Page::Menu) == Key::Options && hit(400, 260, Page::Menu) == Key::Wifi);
    assert(hit(50, 30, Page::Wifi) == Key::Back && hit(400, 30, Page::Wifi) == Key::Rescan);
    assert(hit(200, 100, Page::Wifi) == Key::Net1 && hit(200, 240, Page::Wifi) == Key::Net4);
    assert(hit(60, 290, Page::Wifi) == Key::Up && hit(160, 290, Page::Wifi) == Key::Down &&
           hit(300, 290, Page::Wifi) == Key::Hidden);
    // Every printable ASCII character can be typed on some layer.
    for (int ch = 33; ch < 127; ch++) {
        bool found = false;
        for (int l = 0; l < 4; l++)
            for (int i = 0; i < 30; i++)
                found |= keyChar(l, i) == ch;
        assert(found);
    }
    // The centre of each key cell maps to that key; the keyboard spans the full width.
    for (int r = 0; r < 3; r++)
        for (int c = 0; c < 10; c++) {
            Key k = hit(keyLeft + c * keyPitch + keyWidth / 2, keyTop + r * keyStep + keyHeight / 2, Page::Keys);
            Key want = r == 2 && c == 0   ? Key::Shift
                       : r == 2 && c == 9 ? Key::Erase
                                          : Key(int(Key::Char0) + r * 10 + c);
            assert(k == want);
        }
    assert(hit(6, 290, Page::Keys) == Key::Mode && hit(200, 290, Page::Keys) == Key::Space &&
           hit(470, 290, Page::Keys) == Key::Connect && hit(470, 20, Page::Keys) == Key::Reveal);
    // Pick a network, type a password with symbols and spaces, then connect.
    Screen v{};
    Schedule sch{};
    v.page = Page::Menu;
    navigate(v, sch, Key::Wifi, 0, 0);
    assert(v.page == Page::Wifi && v.action == Action::Scan);
    v.action = Action::None;
    v.wifi.count = 1;
    strcpy(v.wifi.list[0].ssid, "Nha Tang 2");
    v.wifi.list[0].secure = true;
    navigate(v, sch, Key::Net1, 0, 0);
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
                        navigate(v, sch, Key(int(Key::Char0) + i), 0, 0);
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
    // Settings: four rows, the last picks the assistant. Xiaozhi is the default,
    // including records saved before the field existed (it was a zero byte).
    assert(Options{}.protocol == 0 && Saved{}.valid());
    assert(hit(270, 70, Page::Options) == Key::Minus && hit(430, 70, Page::Options) == Key::Plus);
    assert(hit(270, 120, Page::Options) == Key::Less && hit(430, 120, Page::Options) == Key::More);
    assert(hit(300, 170, Page::Options) == Key::Toggle && hit(300, 218, Page::Options) == Key::Protocol);
    assert(hit(300, 98, Page::Options) == Key::None && hit(100, 218, Page::Options) == Key::None);
    assert(hit(100, 280, Page::Options) == Key::Back && hit(300, 280, Page::Options) == Key::Save);
    Screen o{};
    Schedule os{};
    o.page = Page::Menu;
    navigate(o, os, Key::Options, 0, 0);
    navigate(o, os, Key::Protocol, 0, 0);
    assert(o.choices.protocol == 1 && os.data.options.protocol == 0);
    navigate(o, os, Key::Save, 0, 0);
    assert(os.data.options.protocol == 1 && os.dirty && os.data.valid());
    Saved bad = os.data;
    bad.options.protocol = 2;
    assert(!bad.valid());
    // While Xiaozhi answers on Home, the hidden timer buttons do nothing.
    Screen c{};
    Schedule cs{};
    c.voice = Voice::Playing;
    snprintf(c.talk.reply, sizeof c.talk.reply, "Xin chào");
    assert(c.chatting());
    navigate(c, cs, Key::Plus, 0, 0);
    navigate(c, cs, Key::Start, 0, 0);
    assert(c.minutes == 5 && !cs.data.deadline);
    navigate(c, cs, Key::Menu, 0, 0);
    assert(c.page == Page::Menu);
    c.info.options.protocol = 1;
    assert(!c.chatting());
    // Update page: opened from the Menu title bar, checks at once; the big
    // button installs once a newer version is known; leaving waits for writing.
    assert(hit(400, 30, Page::Menu) == Key::Update && hit(200, 30, Page::Menu) == Key::None);
    assert(hit(50, 30, Page::Update) == Key::Back && hit(240, 150, Page::Update) == Key::Check);
    assert(hit(240, 260, Page::Update) == Key::None);
    Screen u{};
    Schedule us{};
    u.page = Page::Menu;
    navigate(u, us, Key::Update, 0, 0);
    assert(u.page == Page::Update && u.action == Action::Check);
    u.action = Action::None;
    u.update.state = Upgrade::Available;
    navigate(u, us, Key::Check, 0, 0);
    assert(u.action == Action::Install);
    u.action = Action::None;
    u.update.state = Upgrade::Downloading;
    navigate(u, us, Key::Back, 0, 0);
    navigate(u, us, Key::Check, 0, 0);
    assert(u.page == Page::Update && u.action == Action::None);
    u.update.state = Upgrade::Failed;
    navigate(u, us, Key::Check, 0, 0);
    assert(u.action == Action::Check);
    navigate(u, us, Key::Back, 0, 0);
    assert(u.page == Page::Menu);
    u.action = Action::None;
    u.update.state = Upgrade::Receiving; // a phone upload started meanwhile
    navigate(u, us, Key::Update, 0, 0);
    assert(u.page == Page::Update && u.action == Action::None);
    puts("Calendar, timer, touch, Wi-Fi keyboard, settings and update tests passed");
}
