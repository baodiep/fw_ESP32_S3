#include "desk.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
using namespace desk;
static calc::Calculator type(const std::string &keys) {
    calc::Calculator c;
    for (char k : keys)
        c.press(k);
    return c;
}
static bool is(const std::string &keys, double expect) {
    const auto c = type(keys);
    return c.fault == calc::Fault::None && std::fabs(c.value - expect) < 1e-9 * std::max(1., std::fabs(expect));
}
static std::string shown(const std::string &keys) {
    char out[128];
    type(keys).show(out, sizeof out);
    return out;
}
static std::string written(double v) {
    char out[64];
    info::price(v, out, sizeof out);
    return out;
}
int main() {
    // The calculator.
    assert(is("2+3*4", 14) && is("(2+3(*4", 20) && is("10-4-3", 3) && is("100/8/2", 6.25) && is("-5+2", -3));
    assert(is("200+10%", 220) && is("200-10%", 180) && is("200*10%", 20) && is("50%", .5) && is("6*-2", -12));
    assert(is("2(3+4", 14) && is("0.1+0.2", .3) && is("007", 7) && is("1..5", 1.5) && is("5+*3", 15) && is("(2+3(4", 20));
    assert(is("8/2=+1", 5) && is("8/2=9", 9) && is("12B", 1) && is("1/3=*3", 1));
    assert(type("5/0").fault == calc::Fault::Zero && type("5/0=").fault == calc::Fault::Zero && !type("5/0=").done);
    for (const char *k : {"", "2+", "(", "-", ".", "2*(", "9C", "%", "*"})
        assert(type(k).fault == calc::Fault::Unfinished);
    assert(type("999999999999999*999999999999999").fault == calc::Fault::Large);
    assert(shown("1234567.5*2") == "1.234.567,5 × 2" && shown("-3-4/(2") == "-3 - 4 ÷ (2" && shown("0.1+0.2=") == "0,3");
    assert(shown("1/3=") == "0,33333333333" && shown("2/4=") == "0,5" && shown("5-5=") == "0" && shown("1000*1000=") == "1.000.000");
    { // any keys at all: no crash, and the text stays inside
        games::Random r(9);
        calc::Calculator c;
        for (int i = 0; i < 300000; i++) {
            c.press(calc::keys[r.below(calc::keyCount)]);
            char out[128];
            c.show(out, sizeof out);
            assert(strlen(c.text) < sizeof c.text && strlen(out) < 100);
        }
    }
    assert(written(135500000) == "135.500.000" && written(25940.4) == "25.940" && written(1.1712) == "1,17" &&
           written(.03854) == "0,0385" && written(.0000204321) == "0,00002043" && written(0) == "0" && written(999) == "999");

    // Prices, from answers of 26 December 2026, shortened.
    const std::string rates = R"({"result":"success","time_last_update_unix":1798243351,"base_code":"USD","rates":{"USD":1,"AED":3.6725,)"
                              R"("CNY":6.688591,"EUR":0.85,"GBP":0.74,"JPY":155.5,"VND":25700.5,"KRW":1450.2}})",
                      sjc = R"({"success":true,"latestDate":"08:34 26/12/2026","data":[{"Id":1,"TypeName":"Vàng SJC 1L, 10L, 1KG",)"
                            R"("Buy":"131,500","BuyValue":131500000.0000,"Sell":"135,500","SellValue":135500000.0000,"SellDiffer":null},)"
                            R"({"Id":17,"TypeName":"Vàng SJC 5 chỉ","SellValue":135520000.0000}]})",
                      gold = R"({"currency":"USD","currencySymbol":"$","exchangeRate":1.0,"name":"Gold","price":3636.98999,"symbol":"XAU"})";
    info::Money m;
    assert(!info::readSjc(sjc, m)); // needs the dong
    assert(info::readRates(rates, m) && info::readSjc(sjc, m) && info::readPrice(gold, info::GoldWorld, m));
    assert(!info::readPrice(gold, info::Bitcoin, m) && m.usd[info::Bitcoin] == 0);
    assert(std::fabs(m.convert(1, info::GoldSjc, info::Dong) - 135500000) < 1 && std::fabs(m.convert(100, info::Dollar, info::Dong) - 2570050) < 1);
    assert(std::fabs(m.convert(2, 5, info::Dollar) - 2 / .85) < 1e-9 && m.convert(1, info::Dollar, info::Bitcoin) == 0);
    for (const std::string &bad : {std::string(), std::string("<html>"), rates.substr(0, 90), std::string("{\"rates\":{\"USD\":1}}")}) {
        info::Money none;
        assert(!info::readRates(bad, none) && !info::readSjc(bad, m) && !info::readPrice(bad, info::GoldWorld, m));
    }
    // What is shown.
    info::Picks p;
    assert(p.valid() && p.count() == 8 && !strcmp(info::kinds[p.at(0)].code, "SJC") && p.at(8) == -1);
    assert(p.toggle(9) && p.toggle(10) && !p.toggle(11) && p.count() == 10 && p.valid());
    assert(p.toggle(p.base) && p.base == info::GoldSjc && p.valid());
    while (p.toggle(p.at(0)))
        assert(p.valid());
    assert(p.count() == 2);

    // Weather.
    std::string hours, temps, rain, codes;
    for (int i = 0; i < 13; i++) {
        char t[32];
        snprintf(t, sizeof t, "%s\"2026-12-%02dT%02d:00\"", i ? "," : "", i < 5 ? 26 : 27, (19 + i) % 24);
        hours += t;
        temps += (i ? "," : "") + std::to_string(20 - i) + ".5";
        rain += (i ? "," : "") + (i == 3 ? std::string("null") : std::to_string(i * 5));
        codes += (i ? "," : "") + std::to_string(i);
    }
    const std::string weather =
        R"({"latitude":21.05,"current_units":{"temperature_2m":"°C"},"current":{"time":"2026-12-26T19:00","interval":900,"temperature_2m":14.9,)"
        R"("relative_humidity_2m":41,"apparent_temperature":-10.8,"is_day":0,"weather_code":61,"wind_speed_10m":15.8},"hourly_units":{"time":"iso8601"},)"
        R"("hourly":{"time":[)" + hours + R"(],"temperature_2m":[)" + temps + R"(],"precipitation_probability":[)" + rain +
        R"(],"weather_code":[)" + codes + R"(]},"daily_units":{"time":"iso8601"},"daily":{"time":["2026-12-26","2026-12-27","2026-12-28","2026-12-29","2026-12-30"],)"
        R"("weather_code":[3,2,1,0,95],"temperature_2m_max":[21.4,22,23,24,25],"temperature_2m_min":[13.2,14,15,16,17],"precipitation_probability_max":[0,10,null,30,100]}})";
    info::Weather w;
    w.city = 3;
    assert(info::readWeather(weather, w) && w.city == 3 && w.now == 14.9f && w.feels == -10.8f && w.humidity == 41 && !w.day && w.code == 61);
    assert(w.hour[0].hour == 19 && w.hour[1].hour == 22 && w.hour[1].rain == 0 && w.hour[4].hour == 7 && w.hour[4].t == 8.5f && w.hour[4].code == 12);
    assert(w.next[0].weekday == weekday(2026, 12, 26) && w.next[4].weekday == weekday(2026, 12, 30) && w.next[4].code == 95 && w.next[4].rain == 100 &&
           w.next[2].rain == 0 && w.next[0].high == 21.4f && w.next[0].low == 13.2f);
    for (size_t cut = 0; cut < weather.size() - 2; cut += 7) { // broken off anywhere
        info::Weather part;
        part.now = 99;
        if (!info::readWeather(weather.substr(0, cut), part))
            assert(part.now == 99);
    }
    for (int y = 2024; y < 2100; y++)
        for (int mo = 1; mo <= 12; mo++)
            assert(info::weekdayOf(y, mo, 15) == weekday(y, mo, 15));
    for (int i = 0; i < info::cityCount; i++)
        assert(info::weatherUrl(i).find("Asia%2FBangkok") != std::string::npos);

    // On the screen.
    Screen v{};
    Schedule s{};
    auto go = [&](Key k) { navigate(v, s, k, 0, 0); };
    go(launch(Page::Settings));
    go(Key::Home);
    go(launch(Page::Weather));
    go(Key::Choose);
    assert(v.page == Page::Cities);
    go(plus(Key::City0, 1));
    assert(v.page == Page::Weather && v.picks.city == 1 && v.picksDirty);
    go(Key::Choose);
    go(Key::Back);
    assert(v.page == Page::Weather);
    go(Key::Back);
    assert(v.page == Page::Home);
    go(launch(Page::Money));
    v.picksDirty = false;
    go(Key::More10);
    assert(v.amount == 10 && !v.picksDirty);
    go(Key::Convert);
    assert(v.converting);
    go(plus(Key::Row0, 3)); // the dollar
    assert(v.picks.base == info::Dollar && v.amount == 1 && v.picksDirty);
    go(plus(Key::Row0, 9)); // an empty row
    assert(v.picks.base == info::Dollar);
    go(Key::Choose);
    go(plus(Key::Kind0, info::Dollar));
    assert(v.picks.base == info::GoldSjc && v.amount == 1);
    for (int i = 9; i < 13; i++)
        go(plus(Key::Kind0, i));
    assert(v.full && v.picks.count() == 10);
    go(Key::Back);
    assert(v.page == Page::Money);
    go(Key::Fetch);
    assert(v.action == Action::Fetch);
    go(Key::Home);
    go(launch(Page::Calc));
    for (char k : std::string("6*7"))
        go(plus(Key::Calc0, int(strchr(calc::keys, k) - calc::keys)));
    assert(v.calc.value == 42);
    static_assert(int(Key::Voice0) + ai::presetCount < 65536);
    puts("Calculator, prices, weather and their pages passed");
}
