#include "desk.h"
#include <cassert>
#include <cstdio>
#include <cstring>
using namespace desk;

// Simulate a restart by discarding all RAM except the serialized NVS record.
static Schedule reboot(const Schedule &before) {
    uint8_t bytes[sizeof(Saved)];
    assert(before.data.valid());
    memcpy(bytes, &before.data, sizeof bytes);
    Saved saved;
    memcpy(&saved, bytes, sizeof bytes);
    Schedule result;
    result.restore(saved);
    return result;
}
int main() {
    constexpr auto monday = 1704067200LL - zone; // 2024-01-01 00:00 in Vietnam
    constexpr auto eight = monday + 8 * 3600;
    Schedule s;
    assert(s.data.valid());
    s.toggle(30, 555, eight);
    assert(s.remaining(555) == 1800 && s.data.deadline == eight + 1800 && s.dirty);
    s.dirty = false;
    for (int i = 0; i < 600000; i += 17) {
        assert(!s.advance(555 + i, eight + i / 1000));
        assert(!s.dirty);
    }
    auto resumed = reboot(s);
    assert(resumed.pending());
    assert(!resumed.advance(1000, 0) && !resumed.advance(4000, 0));
    assert(!resumed.dirty && !resumed.until);
    assert(!resumed.advance(5000, eight + 1200) && resumed.remaining(5000) == 600);
    assert(!resumed.advance(604999, eight + 1799));
    assert(resumed.advance(605000, eight + 1800) == timerBit);
    assert(!resumed.data.deadline && resumed.data.ringing);
    auto during = reboot(resumed);
    assert(during.data.missed == timerBit && !during.data.ringing);
    during.dismiss();
    assert(!reboot(during).data.missed);
    resumed.dismiss();
    assert(!reboot(resumed).advance(0, eight + 2000));
    auto expired = reboot(s);
    assert(!expired.advance(5000, eight + 2400));
    assert(expired.data.missed == timerBit && !expired.pending());
    assert(reboot(expired).data.missed == timerBit);
    auto onTime = reboot(s);
    assert(onTime.advance(700, eight + 1800) == timerBit);
    onTime.advance(60700, eight + 1860);
    assert(!onTime.data.ringing && onTime.data.missed == timerBit);
    auto canceled = reboot(s);
    canceled.toggle(5, 1000, 0);
    assert(!canceled.data.deadline && !reboot(canceled).advance(1000, eight + 1800));
    Schedule offline;
    offline.toggle(10, 0, 0);
    assert(reboot(offline).data.missed == unanchoredBit);
    offline.advance(100000, eight);
    assert(offline.data.deadline == eight + 500);
    offline.advance(101000, eight - 600);
    assert(offline.remaining(101000) == 499 && offline.data.deadline == eight - 101);
    offline.toggle(10, 102000, 0);
    assert(!offline.advance(600000, 0) && !reboot(offline).pending());

    Schedule weekly;
    Alarm work{0, 480, 31, 1};
    assert(work.after(eight - 1) == eight && work.after(eight) == eight + day);
    assert(work.after(eight + 4 * day) == eight + 7 * day);
    Alarm midnight{0, 0, 1, 1};
    assert(midnight.after(monday - 1) == monday && midnight.after(monday) == monday + 7 * day);
    weekly.setAlarm(0, work, 0);
    assert(!weekly.data.alarms[0].next);
    weekly.advance(0, eight - 120);
    assert(weekly.nextAlarm() == eight);
    weekly.toggle(3, 0, eight - 120);
    assert(weekly.advance(120000, eight) == alarmBit(0));
    weekly.dismiss();
    assert(weekly.remaining(120000) == 60);
    assert(weekly.advance(180000, eight + 60) == timerBit);
    weekly.dismiss();
    auto after = reboot(weekly);
    assert(!after.advance(3000, eight + 1)); // no double ring
    assert(!after.advance(4000, eight - 3600));
    assert(!after.advance(5000, eight + 20));
    assert(after.advance(6000, eight + day + 15) == alarmBit(0));
    auto longBreak = reboot(weekly);
    assert(!longBreak.advance(10, eight + 6 * day) && longBreak.data.missed == alarmBit(0));
    assert(longBreak.nextAlarm() == eight + 7 * day);
    auto late = reboot(weekly);
    assert(late.advance(50, eight + 7 * day + 10) == alarmBit(0));
    assert(late.data.missed == alarmBit(0));
    Schedule together;
    together.setAlarm(1, work, eight - 60);
    together.setAlarm(2, work, eight - 60);
    together.toggle(1, 0, eight - 60);
    assert(together.advance(60000, eight) == (timerBit | alarmBit(1) | alarmBit(2)));
    together.dismiss();
    work.enabled = 0;
    together.setAlarm(1, work, eight + 10);
    assert(!reboot(together).data.alarms[1].next);
    Screen v{};
    Schedule config;
    auto go = [&](Key key) { navigate(v, config, key, 0, eight); };
    go(launch(Page::Alarms));
    for (Key key : {Key::Edit0, Key::Plus, Key::More, Key::Day0, Key::Save})
        go(key);
    assert(v.page == Page::Alarms);
    auto entry = reboot(config).data.alarms[0];
    assert(entry.enabled && entry.minute == 481 && entry.days == 126 && entry.next == eight + day + 60);
    go(Key::Edit0);
    go(Key::Plus);
    go(Key::Back); // without saving
    assert(config.data.alarms[0].minute == 481);
    go(Key::Theme);
    config.data.options.volume = 60;
    config.data.options.brightness = 70;
    Options expected{60, 70, 1};
    assert(reboot(config).data.options == expected);
    auto invalid = config.data;
    invalid.version = 3;
    assert(!invalid.valid());
    invalid = config.data;
    invalid.alarms[2].minute = 1440;
    assert(!invalid.valid());
    puts("Restart, pending sync, misses, clock corrections, weekly alarms and preferences passed");
}
