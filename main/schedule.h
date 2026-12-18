#pragma once
#include <cstdint>
#include <type_traits>

namespace desk {
// Wall time is in UTC seconds, or zero until SNTP/USB provides a valid clock.
// Monotonic milliseconds are only meaningful during a single boot.
constexpr int64_t zone = 7 * 3600;
constexpr int64_t day = 86400;
constexpr int64_t firstTime = 1704067200 - zone, endTime = 4102444800LL - zone;
constexpr unsigned slots = 3;
constexpr uint8_t timerBit = 1, unanchoredBit = 16;
constexpr uint8_t alarmBit(unsigned i) {
    return uint8_t(2u << i);
}
inline bool trusted(int64_t epoch) {
    return epoch >= firstTime && epoch < endTime;
}

struct Alarm {
    int64_t next = 0;
    uint16_t minute = 420;
    uint8_t days = 127; // Bit 0 Monday, bit 6 Sunday
    uint8_t enabled = 0;
    uint32_t reserved = 0;
    bool same(const Alarm &b) const {
        return minute == b.minute && days == b.days && enabled == b.enabled;
    }
    int64_t after(int64_t epoch) const {
        if (!enabled || !epoch || !days)
            return 0;
        auto localDay = (epoch + zone) / day;
        for (int d = 0; d <= 7; d++) {
            auto candidate = (localDay + d) * day - zone + minute * 60;
            if (candidate > epoch && (days & (1u << ((localDay + d + 3) % 7))))
                return candidate;
        }
        return 0;
    }
};
struct Options {
    // protocol: 0 = Xiaozhi (default, and what older records hold), 1 = custom API.
    uint8_t volume = 55, brightness = 80, light = 0, protocol = 0;
    bool operator==(const Options &b) const {
        return volume == b.volume && brightness == b.brightness && light == b.light &&
               protocol == b.protocol;
    }
};
// Keep fixed widths and explicit reserved bytes for the v2 NVS record.
struct Saved {
    int64_t deadline = 0; // -1 means started before first time sync
    Alarm alarms[slots] = {{}, {0, 720}, {0, 1080}};
    Options options{};
    uint8_t minutes = 5, missed = 0, ringing = 0, version = 2;
    bool valid() const {
        if (version != 2 || !minutes || minutes > 120 || missed > 31 || ringing > 15 ||
            options.volume > 100 || options.brightness < 10 || options.brightness > 100 ||
            options.light > 1 || options.protocol > 1 || deadline < -1 ||
            (deadline > 0 && (deadline < firstTime || deadline > endTime + 7200)))
            return false;
        for (const auto &a : alarms)
            if (a.minute >= 1440 || a.days > 127 || a.enabled > 1 || (a.enabled && !a.days) ||
                (a.next && (!a.enabled || a.next < firstTime || a.next > endTime + 7 * day)))
                return false;
        return true;
    }
};
static_assert(sizeof(Saved) == 64 && std::is_trivially_copyable_v<Saved>);

struct Schedule {
    Saved data{};
    int64_t until = 0, silenceAt = 0;
    bool dirty = false;
    bool pending() const { return data.deadline > 0 && !until; }
    int remaining(int64_t ms) const { return until > ms ? int((until - ms + 999) / 1000) : 0; }
    void restore(const Saved &saved) {
        *this = Schedule{};
        data = saved;
        // A power cut during the audible alert must not replay it indefinitely.
        if (data.ringing) {
            data.missed |= data.ringing;
            data.ringing = 0;
            dirty = true;
        }
        if (data.deadline == -1) {
            data.deadline = 0;
            data.missed |= unanchoredBit;
            dirty = true;
        }
    }
    void toggle(int minutes, int64_t ms, int64_t epoch) {
        if (data.deadline || until) {
            until = 0;
            data.deadline = 0;
        } else {
            data.minutes = uint8_t(minutes);
            until = ms + minutes * 60000;
            data.deadline = epoch ? epoch + minutes * 60 : -1;
        }
        dirty = true;
    }
    void setAlarm(unsigned index, const Alarm &edit, int64_t epoch) {
        if (index >= slots || edit.minute >= 1440 || !edit.days || edit.days > 127 || edit.enabled > 1)
            return;
        auto &a = data.alarms[index];
        if (a.same(edit))
            return;
        a = edit;
        a.next = a.after(epoch);
        dirty = true;
    }
    void dismiss() {
        if (data.ringing) {
            data.ringing = 0;
            silenceAt = 0;
            dirty = true;
        } else if (data.missed) {
            data.missed = 0;
            dirty = true;
        }
    }
    int64_t nextAlarm() const {
        int64_t result = 0;
        for (const auto &a : data.alarms)
            if (a.next && (!result || a.next < result))
                result = a.next;
        return result;
    }
    // Returns the mask of new audible events, even when two deadlines coincide.
    uint8_t advance(int64_t ms, int64_t epoch) {
        uint8_t due = 0;
        if (data.ringing && ms >= silenceAt) {
            data.missed |= data.ringing;
            dismiss();
        }
        if (until) {
            if (ms >= until) {
                until = 0;
                data.deadline = 0;
                due |= timerBit;
            } else if (epoch && (data.deadline == -1 || data.deadline - epoch - remaining(ms) > 2 ||
                                 data.deadline - epoch - remaining(ms) < -2)) {
                // Re-anchor after sync, keeping the current countdown monotonic.
                data.deadline = epoch + remaining(ms);
                dirty = true;
            }
        } else if (epoch && data.deadline > 0) {
            if (data.deadline > epoch)
                until = ms + (data.deadline - epoch) * 1000;
            else {
                if (epoch == data.deadline)
                    due |= timerBit;
                else
                    data.missed |= timerBit;
                data.deadline = 0;
                dirty = true;
            }
        }
        if (epoch)
            for (unsigned i = 0; i < slots; i++) {
                auto &a = data.alarms[i];
                if (!a.enabled || a.next > epoch)
                    continue;
                if (a.next) {
                    // After a long outage report earlier missed occurrences, but also
                    // ring if sync happens within this minute's scheduled occurrence.
                    auto latest = (epoch + zone) / day * day - zone + a.minute * 60;
                    if (a.next < latest || epoch - a.next >= 60)
                        data.missed |= alarmBit(i);
                    if (latest >= a.next && latest <= epoch && epoch - latest < 60 &&
                        (a.days & (1u << (((epoch + zone) / day + 3) % 7))))
                        due |= alarmBit(i);
                }
                a.next = a.after(epoch);
                dirty = true;
            }
        if (due) {
            data.ringing |= due;
            silenceAt = ms + 60000;
            dirty = true;
        }
        return due;
    }
};
} // namespace desk
