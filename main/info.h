#pragma once
#include "calc.h"
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>

// Weather and money: what can be chosen, and readers for the answers of the
// services. No hardware here, so the host tests run it on real answers.
namespace info {
struct City {
    const char *name;
    float lat, lon;
};
constexpr City cities[] = {
    {"Hà Nội", 21.03f, 105.85f},     {"TP.HCM", 10.78f, 106.70f},       {"Đà Nẵng", 16.07f, 108.22f},
    {"Hải Phòng", 20.86f, 106.68f},  {"Cần Thơ", 10.04f, 105.78f},      {"Huế", 16.46f, 107.59f},
    {"Hạ Long", 20.95f, 107.08f},    {"Thái Nguyên", 21.59f, 105.85f},  {"Nam Định", 20.43f, 106.17f},
    {"Thanh Hóa", 19.81f, 105.78f},  {"Vinh", 18.68f, 105.68f},         {"Quy Nhơn", 13.78f, 109.22f},
    {"Nha Trang", 12.24f, 109.19f},  {"Đà Lạt", 11.94f, 108.44f},       {"B. Ma Thuột", 12.67f, 108.04f},
    {"Vũng Tàu", 10.35f, 107.08f},   {"Biên Hòa", 10.95f, 106.82f},     {"Cà Mau", 9.18f, 105.15f}};
constexpr int cityCount = sizeof cities / sizeof *cities;

struct Kind {
    const char *code; // as the exchange rate service names it, or ours for the first three
    const char *name;
    double amount; // to start with, when this one is the base
};
enum { GoldSjc, GoldWorld, Bitcoin, Dong, Dollar };
constexpr Kind kinds[] = {
    {"SJC", "Vàng (lượng)", 1}, {"XAU", "Vàng (ounce)", 1}, {"BTC", "Bitcoin", 1},
    {"VND", "VND Việt Nam", 1e5},   {"USD", "USD Mỹ", 1},          {"EUR", "EUR Euro", 1},
    {"JPY", "JPY Yên Nhật", 1000},  {"CNY", "CNY Tệ TQ", 1},       {"GBP", "GBP Bảng Anh", 1},
    {"AUD", "AUD Úc", 1},           {"CAD", "CAD Canada", 1},      {"CHF", "CHF Thụy Sĩ", 1},
    {"SGD", "SGD Singapore", 1},    {"THB", "THB Baht Thái", 1},   {"KRW", "KRW Won Hàn", 1000},
    {"HKD", "HKD Hồng Kông", 1},    {"TWD", "TWD Đài Loan", 1},    {"MYR", "MYR Malaysia", 1}};
constexpr int kindCount = sizeof kinds / sizeof *kinds, shownMost = 10;

// Saved in flash.
struct Picks {
    uint8_t version = 1, city = 0, base = Dong, reserved = 0;
    uint32_t shown = 0x1fd; // gold, dollar, dong, euro, yen, yuan, pound, bitcoin
    int count() const { return __builtin_popcount(shown); }
    bool valid() const {
        return version == 1 && city < cityCount && base < kindCount && shown < 1u << kindCount && count() >= 2 &&
               count() <= shownMost && (shown >> base & 1);
    }
    int at(int row) const { // the kind on a row, or -1
        for (int i = 0; i < kindCount; i++)
            if ((shown >> i & 1) && !row--)
                return i;
        return -1;
    }
    bool toggle(int i) { // false when that would leave too few or too many
        const uint32_t next = shown ^ 1u << i;
        const int n = __builtin_popcount(next);
        if (n < 2 || n > shownMost)
            return false;
        shown = next;
        if (!(shown >> base & 1))
            base = uint8_t(at(0));
        return true;
    }
};
enum class Load : uint8_t { None, Busy, Ready, Failed };
struct Money {
    double usd[kindCount]{}; // what one unit is worth; 0 when not known
    int64_t time{};          // of the last answer
    Load state{};
    // How much of `to` the amount of `from` buys, or 0.
    double convert(double amount, int from, int to) const { return usd[to] > 0 ? amount * usd[from] / usd[to] : 0; }
};
struct Weather {
    static constexpr int hours = 5, days = 5;
    int8_t city = -1;
    Load state{};
    int64_t time{};
    float now{}, feels{}, wind{};
    uint8_t humidity{}, code{};
    bool day{};
    struct Hour {
        uint8_t hour, code, rain;
        float t;
    } hour[hours]{};
    struct Day {
        uint8_t weekday, code, rain; // weekday as in desk::weekday
        float low, high;
    } next[days]{};
};

// The number after "key": from `from` on; quoted numbers count as well.
inline bool number(const std::string &json, const char *key, double &out, size_t from = 0) {
    const std::string name = std::string("\"") + key + "\"";
    size_t at = json.find(name, from);
    if (at == std::string::npos)
        return false;
    at = json.find_first_not_of(" \t\r\n:\"", at + name.size());
    if (at == std::string::npos)
        return false;
    char *end;
    const double v = strtod(json.c_str() + at, &end);
    if (end == json.c_str() + at || !(v > -1e15 && v < 1e15))
        return false;
    out = v;
    return true;
}
// Text or number `i` of the list after "key": from `from` on.
inline bool item(const std::string &json, const char *key, int i, size_t from, std::string &out) {
    size_t at = json.find(std::string("\"") + key + "\":[", from);
    if (at == std::string::npos)
        return false;
    at = json.find('[', at) + 1;
    const size_t end = json.find(']', at);
    if (end == std::string::npos)
        return false;
    while (i--) {
        at = json.find(',', at) + 1;
        if (!at || at > end)
            return false;
    }
    out = json.substr(at, std::min(json.find(',', at), end) - at);
    out.erase(std::remove(out.begin(), out.end(), '"'), out.end());
    return !out.empty() && out != "null";
}
inline bool readRates(const std::string &json, Money &m) {
    const size_t from = json.find("\"rates\"");
    double usd = 0;
    if (from == std::string::npos || !number(json, "USD", usd, from) || usd != 1)
        return false;
    for (int i = Dong; i < kindCount; i++)
        if (double v; number(json, kinds[i].code, v, from) && v > 0)
            m.usd[i] = 1 / v;
    return m.usd[Dong] > 0;
}
inline bool readPrice(const std::string &json, int kind, Money &m) { // gold-api.com
    double v = 0;
    if (json.find(std::string("\"symbol\":\"") + kinds[kind].code + "\"") == std::string::npos ||
        !number(json, "price", v) || v <= 0)
        return false;
    m.usd[kind] = v;
    return true;
}
// The first line is the one-tael bar; what the shop sells it for. Needs the
// dong, so it comes after readRates().
inline bool readSjc(const std::string &json, Money &m) {
    double v = 0;
    const size_t at = json.find("SJC 1L");
    if (at == std::string::npos || !number(json, "SellValue", v, at) || v < 1e6 || !(m.usd[Dong] > 0))
        return false;
    m.usd[GoldSjc] = v * m.usd[Dong];
    return true;
}
inline std::string weatherUrl(int city) {
    char url[420];
    snprintf(url, sizeof url,
             "https://api.open-meteo.com/v1/forecast?latitude=%.2f&longitude=%.2f&current=temperature_2m,"
             "relative_humidity_2m,apparent_temperature,is_day,weather_code,wind_speed_10m&hourly=temperature_2m,"
             "precipitation_probability,weather_code&daily=weather_code,temperature_2m_max,temperature_2m_min,"
             "precipitation_probability_max&forecast_days=5&forecast_hours=13&timezone=Asia%%2FBangkok",
             double(cities[city].lat), double(cities[city].lon));
    return url;
}
inline int weekdayOf(int y, int m, int d) { // 0 is Monday
    static constexpr int8_t shift[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
    y -= m < 3;
    return (y + y / 4 - y / 100 + y / 400 + shift[m - 1] + d + 6) % 7;
}
inline bool readWeather(const std::string &json, Weather &w) {
    const size_t now = json.find("\"current\":{"), hourly = json.find("\"hourly\":{"), daily = json.find("\"daily\":{");
    if (now == std::string::npos || hourly == std::string::npos || daily == std::string::npos)
        return false;
    double t, feels, wind, humidity, code, day;
    if (!number(json, "temperature_2m", t, now) || !number(json, "apparent_temperature", feels, now) ||
        !number(json, "wind_speed_10m", wind, now) || !number(json, "relative_humidity_2m", humidity, now) ||
        !number(json, "weather_code", code, now) || !number(json, "is_day", day, now))
        return false;
    Weather out;
    out.now = float(t), out.feels = float(feels), out.wind = float(wind);
    out.humidity = uint8_t(std::clamp(humidity, 0., 100.)), out.code = uint8_t(std::clamp(code, 0., 99.));
    out.day = day != 0;
    auto small = [](const std::string &text, int most) { return uint8_t(std::clamp(atoi(text.c_str()), 0, most)); };
    std::string when, a, b, c, d;
    for (int i = 0; i < Weather::hours; i++) { // now, then every third hour
        const int k = i * 3;
        if (!item(json, "time", k, hourly, when) || when.size() < 13 || !item(json, "temperature_2m", k, hourly, a) ||
            !item(json, "weather_code", k, hourly, b))
            return false;
        out.hour[i] = {small(when.substr(11, 2), 23), small(b, 99),
                       item(json, "precipitation_probability", k, hourly, c) ? small(c, 100) : uint8_t(0),
                       strtof(a.c_str(), nullptr)};
    }
    for (int i = 0; i < Weather::days; i++) {
        int y, m, n;
        if (!item(json, "time", i, daily, when) || sscanf(when.c_str(), "%4d-%2d-%2d", &y, &m, &n) != 3 || m < 1 ||
            m > 12 || !item(json, "weather_code", i, daily, a) || !item(json, "temperature_2m_min", i, daily, b) ||
            !item(json, "temperature_2m_max", i, daily, c))
            return false;
        out.next[i] = {uint8_t(weekdayOf(y, m, n)), small(a, 99),
                       item(json, "precipitation_probability_max", i, daily, d) ? small(d, 100) : uint8_t(0),
                       strtof(b.c_str(), nullptr), strtof(c.c_str(), nullptr)};
    }
    out.city = w.city;
    w = out;
    return true;
}
enum class Sky : uint8_t { Clear, Partly, Cloudy, Fog, Rain, Storm };
constexpr Sky sky(int code) { // WMO weather codes
    return code <= 1 ? Sky::Clear : code == 2 ? Sky::Partly : code == 3 ? Sky::Cloudy : code <= 48 ? Sky::Fog
           : code < 95 ? Sky::Rain : Sky::Storm;
}
constexpr const char *skyName(int code) {
    return code == 0   ? "Trời quang"
           : code == 1 ? "Ít mây"
           : code == 2 ? "Có mây"
           : code == 3 ? "Nhiều mây"
           : code <= 48 ? "Sương mù"
           : code <= 57 ? "Mưa phùn"
           : code == 61 || code == 80 ? "Mưa nhỏ"
           : code == 63 || code == 81 ? "Mưa vừa"
           : code == 65 || code == 82 ? "Mưa to"
           : code >= 95                ? "Mưa dông"
           : code >= 66 && code <= 67 ? "Mưa lạnh"
                                      : "Tuyết";
}
// Enough digits to be useful at any size: 25.940 • 1,17 • 0,0385 • 0,00002043.
inline void price(double v, char *out, size_t cap) {
    calc::number(v, out, cap, v >= 1000 ? 0 : v >= 1 ? 2 : v >= .01 ? 4 : 8);
}
} // namespace info
