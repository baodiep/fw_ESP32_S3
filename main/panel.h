#pragma once
#include <cstdint>
// Between the picture (landscape or portrait, any of four quarter turns) and
// the ST77922, which is always addressed as 320 x 480 portrait.
namespace fnk {
constexpr int count = 480 * 8; // pixels sent at a time
// Rows of the picture in one strip.
constexpr int rows(int turn) {
    return turn & 1 ? 12 : 8;
}
struct Window {
    int x0, x1, y0, y1; // inclusive, on the panel
};
inline Window window(int turn, int y) {
    switch (turn) {
    case 0: return {320 - y - 8, 319 - y, 0, 479};
    case 1: return {0, 319, y, y + 11};
    case 2: return {y, y + 7, 0, 479};
    default: return {0, 319, 480 - y - 12, 479 - y};
    }
}
// Reorders a strip into the panel's own pixel order.
inline void rotate(int turn, const uint16_t *src, uint16_t *dst) {
    switch (turn) {
    case 0:
        for (int j = 0; j < 8; j++)
            for (int x = 0; x < 480; x++)
                dst[x * 8 + 7 - j] = *src++;
        break;
    case 2:
        for (int j = 0; j < 8; j++)
            for (int x = 0; x < 480; x++)
                dst[(479 - x) * 8 + j] = *src++;
        break;
    case 1:
        for (int i = 0; i < count; i++)
            dst[i] = src[i];
        break;
    default:
        for (int i = 0; i < count; i++)
            dst[count - 1 - i] = src[i];
    }
}
// The first finger in a touch report, in panel coordinates.
inline bool locate(const uint8_t *p, unsigned points, int &x, int &y) {
    for (unsigned n = 0; n < points; n++, p += 7) {
        if (!(p[0] & 0x80))
            continue;
        int px = ((p[0] & 63) << 8) | p[1], py = ((p[2] & 63) << 8) | p[3];
        if (px < 320 && py < 480)
            return x = px, y = py, true;
    }
    return false;
}
// Panel coordinates to picture coordinates.
inline void place(int turn, int px, int py, int &x, int &y) {
    switch (turn) {
    case 0: x = py, y = 319 - px; break;
    case 1: x = px, y = py; break;
    case 2: x = 479 - py, y = px; break;
    default: x = 319 - px, y = 479 - py;
    }
}
} // namespace fnk
