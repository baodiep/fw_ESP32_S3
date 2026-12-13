#include "panel.h"
#include "desk.h"
#include <cassert>
#include <cstdio>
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
    Timer t;
    assert(!t.tick(1));
    t.set(1234, 60);
    assert(t.remaining(1234) == 60 && t.remaining(61233) == 1);
    assert(!t.tick(61233) && t.tick(61234) && t.ringing && !t.tick(62000));
    t.set(62000, 0);
    assert(!t.ringing && !t.deadline);
    t.set(65000, 600);
    t.set(66000, 0);
    assert(!t.tick(999999));
    assert(hit(32, 190) == Key::Minus && hit(240, 215) == Key::Plus);
    assert(hit(342, 219) == Key::Start && hit(280, 280) == Key::Ask && hit(0, 0) == Key::None);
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
    puts("Calendar, timer and touch tests passed");
}
