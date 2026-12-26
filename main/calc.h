#pragma once
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

// The calculator: an expression typed key by key, with × and ÷ before + and −.
// Numbers are shown the Vietnamese way: 1.234.567,89.
namespace calc {
// Writes `v` with up to `decimals` digits after the comma, without zeros at
// the end, and dots between thousands when `group`.
inline void number(double v, char *out, size_t cap, int decimals, bool group = true) {
    char raw[48], text[72];
    snprintf(raw, sizeof raw, "%.*f", decimals, v);
    if (strchr(raw, '.')) {
        size_t n = strlen(raw);
        while (raw[n - 1] == '0')
            raw[--n] = 0;
        if (raw[n - 1] == '.')
            raw[--n] = 0;
    }
    if (!strcmp(raw, "-0"))
        strcpy(raw, "0");
    const char *p = raw;
    size_t n = 0;
    if (*p == '-')
        text[n++] = *p++;
    const size_t whole = strcspn(p, ".");
    for (size_t i = 0; p[i]; i++) {
        if (group && i && i < whole && (whole - i) % 3 == 0)
            text[n++] = '.';
        text[n++] = p[i] == '.' ? (group ? ',' : '.') : p[i];
    }
    text[n] = 0;
    snprintf(out, cap, "%s", text);
}
enum class Fault : uint8_t { None, Unfinished, Zero, Large };
constexpr char keys[] = "0123456789.%+-*/CB(="; // C clears, B erases, ( is both brackets
constexpr int keyCount = sizeof keys - 1;

struct Calculator {
    char text[41]{};
    double value{};
    Fault fault = Fault::Unfinished;
    bool done{}; // `text` is a result: a digit starts anew

  private:
    struct Term {
        double v;
        bool percent;
    };
    struct Reader {
        const char *p;
        Fault fault = Fault::None;
        double fail(Fault f) {
            if (fault == Fault::None)
                fault = f;
            return 0;
        }
        Term factor() {
            if (*p == '-') {
                ++p;
                Term t = factor();
                return {-t.v, t.percent};
            }
            double v = 0;
            if (*p == '(') {
                ++p;
                v = sum();
                if (*p == ')')
                    ++p;
                else if (*p)
                    fail(Fault::Unfinished);
            } else {
                char *end;
                if (!((*p >= '0' && *p <= '9') || *p == '.'))
                    return {fail(Fault::Unfinished), false};
                v = strtod(p, &end);
                if (end == p) // a point alone
                    return {fail(Fault::Unfinished), false};
                p = end;
            }
            bool percent = false;
            for (; *p == '%'; ++p)
                v /= 100, percent = true;
            return {v, percent};
        }
        Term product() {
            Term t = factor();
            while (fault == Fault::None && (*p == '*' || *p == '/')) {
                const char op = *p++;
                const double r = factor().v;
                if (op == '/' && r == 0 && fault == Fault::None)
                    fail(Fault::Zero);
                else
                    t.v = op == '*' ? t.v * r : t.v / r;
                t.percent = false;
            }
            return t;
        }
        double sum() {
            double v = product().v;
            while (fault == Fault::None && (*p == '+' || *p == '-')) {
                const char op = *p++;
                const Term t = product();
                const double r = t.percent ? v * t.v : t.v; // 200 + 10% is 220
                v += op == '+' ? r : -r;
            }
            return v;
        }
    };
    static bool digit(char c) { return c >= '0' && c <= '9'; }
    void work() {
        Reader r{text};
        value = r.sum();
        fault = *r.p && r.fault == Fault::None ? Fault::Unfinished : r.fault;
        if (fault == Fault::None && !(std::fabs(value) < 1e15))
            fault = Fault::Large;
    }

  public:
    static int decimals(double v) { // twelve digits in all
        int whole = 1;
        for (double x = std::fabs(v); x >= 10 && whole < 15; x /= 10)
            ++whole;
        return whole < 12 ? 12 - whole : 0;
    }
    void press(char key) {
        size_t n = strlen(text);
        const char last = n ? text[n - 1] : 0;
        const bool closed = digit(last) || last == '.' || last == ')' || last == '%';
        if (key == 'C') {
            *this = Calculator{};
            return;
        }
        if (key == '=') {
            work();
            if (fault == Fault::None) {
                number(value, text, sizeof text, decimals(value), false);
                done = true;
            }
            return;
        }
        if (key == 'B') {
            if (n)
                text[n - 1] = 0;
            done = false;
            work();
            return;
        }
        const bool anew = done && (digit(key) || key == '.' || key == '(');
        done = false;
        if (anew) {
            text[0] = 0;
            press(key);
            return;
        }
        int open = 0;
        for (const char *p = text; *p; p++)
            open += (*p == '(') - (*p == ')');
        if (key == '(' && closed) {
            if (!open) { // "2(" means 2 × (
                press('*');
                if (strlen(text) > n)
                    press('(');
                return;
            }
            key = ')';
        }
        if (key == '(' && open >= 6)
            return;
        if (digit(key) || key == '.') {
            if (last == ')' || last == '%')
                press('*'), n = strlen(text);
            size_t from = n;
            while (from && (digit(text[from - 1]) || text[from - 1] == '.'))
                --from;
            if (key == '.' && strchr(text + from, '.'))
                return;
            if (n - from >= 15)
                return;
            if (n - from == 1 && text[from] == '0' && key != '.')
                text[--n] = 0; // 07 is 7
        } else if (key == '%' && !closed)
            return;
        else if (key == '+' || key == '*' || key == '/' || key == '-') {
            if (key == '-' && (!n || last == '(' || last == '*' || last == '/'))
                ; // a sign
            else if (!closed) { // the last operator was a slip
                while (n && strchr("+-*/", text[n - 1]))
                    text[--n] = 0;
                if (!n || text[n - 1] == '(') {
                    work();
                    return;
                }
            }
        }
        if (n + 1 < sizeof text) {
            text[n] = key;
            text[n + 1] = 0;
        }
        work();
    }
    // The expression as shown.
    void show(char *out, size_t cap) const {
        size_t n = 0;
        out[0] = 0;
        auto put = [&](const char *t) { n += n < cap ? snprintf(out + n, cap - n, "%s", t) : 0; };
        for (const char *p = text; *p;) {
            if (digit(*p) || *p == '.') {
                const size_t length = strspn(p, "0123456789."), whole = strcspn(p, ".") < length ? strcspn(p, ".") : length;
                for (size_t i = 0; i < length; i++) {
                    if (i && i < whole && (whole - i) % 3 == 0)
                        put(".");
                    const char c[2] = {p[i] == '.' ? ',' : p[i], 0};
                    put(c);
                }
                p += length;
                continue;
            }
            const char c[2] = {*p, 0};
            put(*p == '*' ? " × " : *p == '/' ? " ÷ " : *p == '+' ? " + " : *p != '-' ? c
                : p == text || strchr("(*/", p[-1]) ? "-" : " - ");
            ++p;
        }
    }
};
} // namespace calc
