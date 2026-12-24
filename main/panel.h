#pragma once
#include "desk.h"
namespace fnk {
constexpr int rows = 8, count = 480 * rows;
inline void rotate(const uint16_t *src, uint16_t *dst) {
    // A horizontal band becomes an 8 x 480 strip on the native portrait panel.
    for (int x = 0; x < 480; x++)
        for (int y = 0; y < rows; y++)
            dst[x * rows + rows - 1 - y] = src[y * 480 + x];
}
// Finds the first finger in a touch report, in landscape coordinates.
inline bool locate(const uint8_t *p, unsigned points, int &x, int &y) {
    for (unsigned n = 0; n < points; n++, p += 7) {
        if (!(p[0] & 0x80))
            continue;
        int px = ((p[0] & 63) << 8) | p[1], py = ((p[2] & 63) << 8) | p[3];
        if (px < 320 && py < 480)
            return x = py, y = 319 - px, true;
    }
    return false;
}
inline desk::Key decode(const uint8_t *p, unsigned points, desk::Page page = desk::Page::Home) {
    int x, y;
    return locate(p, points, x, y) ? desk::hit(x, y, page) : desk::Key::None;
}
} // namespace fnk
