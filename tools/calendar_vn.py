"""Build lunar month starts for the UTC+7 civil day. Requires ephem==4.2.1."""
from datetime import datetime, timedelta, timezone
from pathlib import Path
import math
import ephem

VN = timezone(timedelta(hours=7))


def local_day(when):
    return when.datetime().replace(tzinfo=timezone.utc).astimezone(VN).date()


def sector(day):
    # A lunar month without a major solar term is a leap-month candidate.
    midnight = datetime.combine(day, datetime.min.time(), VN).astimezone(timezone.utc)
    instant = ephem.Date(midnight.replace(tzinfo=None))
    sun = ephem.Sun(instant)
    eq = ephem.Equatorial(sun.g_ra, sun.g_dec, epoch=instant)
    return int(float(ephem.Ecliptic(eq, epoch=eq.epoch).lon) * 6 / math.pi)


def winter_month(y):
    solstice = ephem.next_winter_solstice(str(y) + '/12/1')
    first = ephem.previous_new_moon(solstice)
    nxt = ephem.next_new_moon(first + 1)
    return nxt if local_day(nxt) == local_day(solstice) else first


def calendar():
    for y in range(1999, 2100):
        t = winter_month(y)
        days = [local_day(t)]
        stop = local_day(winter_month(y + 1))
        while days[-1] < stop:
            t = ephem.next_new_moon(t + 1)
            days.append(local_day(t))
        assert days[-1] == stop and len(days) in (13, 14)
        leap_index = -1
        if len(days) == 14:
            leap_index = next(i for i in range(1, 13) if sector(days[i]) == sector(days[i + 1]))
        for i, start in enumerate(days[:-1]):
            assert (days[i + 1] - start).days in (29, 30)
            month = 10 + i - int(0 <= leap_index <= i)
            yield (int(start.strftime('%Y%m%d')), y + month // 12, month % 12 + 1, int(i == leap_index))


if __name__ == '__main__':
    rows = ['{%d,%d,%d,%d},' % row for row in calendar()]
    Path(__file__).resolve().parents[1].joinpath('main/months.inc').write_text('\n'.join(rows)+'\n')
