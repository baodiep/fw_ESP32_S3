#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
// Builds one row of a frame between two finished pictures. Rows go straight
// to the display buffer, so an animation never writes to PSRAM.
struct Motion {
    enum Kind : uint8_t { Still, Pager, Sheet, Zoom, Push, Fade } kind = Still;
    int W = 480, H = 320;
    // `under` is shown at t = 0 and `over` at t = 1, for every kind.
    const uint16_t *under = nullptr, *over = nullptr, *wall = nullptr;
    float t = 0;
    int dir = 1;                // Pager and Push: 1 when `over` comes from the right
    int top = 0, bottom = 0;    // Pager: rows outside stay in place
    int ix = 0, iy = 0, iw = 1; // Zoom: the icon the app grows from
};
inline uint16_t blend565(uint16_t a, uint16_t b, unsigned k) { // k of 32 parts of b
    unsigned x = __builtin_bswap16(a), y = __builtin_bswap16(b);
    x = (x | (x << 16)) & 0x07e0f81f, y = (y | (y << 16)) & 0x07e0f81f;
    x = ((x * (32 - k) + y * k) >> 5) & 0x07e0f81f;
    return __builtin_bswap16(uint16_t(x | (x >> 16)));
}
inline void composeRow(const Motion &m, int y, uint16_t *out) {
    const int W = m.W, H = m.H;
    const size_t bytes = W * 2;
    const uint16_t *under = m.under + y * W, *over = m.over ? m.over + y * W : under;
    const float t = std::clamp(m.t, 0.f, 1.f);
    if (m.kind == Motion::Still || t <= 0) {
        memcpy(out, under, bytes);
        return;
    }
    if (t >= 1) {
        memcpy(out, over, bytes);
        return;
    }
    switch (m.kind) {
    case Motion::Pager: {
        if (y < m.top || y >= m.bottom) {
            memcpy(out, under, bytes);
            return;
        }
        // Only what differs from the wallpaper moves, over a still wallpaper.
        const uint16_t *wall = m.wall + y * W;
        memcpy(out, wall, bytes);
        const int d = int(t * W + .5f) * m.dir;
        auto shift = [&](const uint16_t *page, int by) { // page pixel x lands on x - by
            for (int x = std::max(0, -by), end = std::min(W, W - by); x < end; ++x)
                if (page[x + by] != wall[x + by])
                    out[x] = page[x + by];
        };
        shift(under, d);
        shift(over, d - m.dir * W);
        return;
    }
    case Motion::Sheet: {
        int edge = int(t * H + .5f);
        memcpy(out, y < edge ? m.over + (y + H - edge) * W : under, bytes);
        return;
    }
    case Motion::Push: {
        // The new page slides over; the old one gives way at a third of the speed.
        int d = int(t * W + .5f), slow = d / 3;
        if (m.dir > 0) {
            memcpy(out, under + slow, (W - d) * 2);
            memcpy(out + W - d, over, d * 2);
        } else {
            memcpy(out, over + W - d, d * 2);
            memcpy(out + d, under + d - slow, (W - d) * 2);
        }
        return;
    }
    case Motion::Fade:
        for (int x = 0; x < W; ++x)
            out[x] = blend565(under[x], over[x], unsigned(t * 32));
        return;
    case Motion::Zoom: {
        memcpy(out, under, bytes);
        const float x0 = m.ix * (1 - t), y0 = m.iy * (1 - t), w = m.iw + (W - m.iw) * t, h = m.iw + (H - m.iw) * t;
        const int left = int(x0), top = int(y0), right = std::min(W, int(x0 + w)), low = std::min(H, int(y0 + h));
        if (y < top || y >= low || right - left < 2)
            return;
        // Rounded corners that straighten as the app fills the screen.
        const int r = int(15 * (1 - t) + 1), e = std::min(y - top, low - 1 - y);
        int cut = 0;
        if (e < r)
            while (cut < r && (r - cut) * (r - cut) + (r - e) * (r - e) > r * r + r)
                ++cut;
        const uint32_t step = uint32_t(W * 65536.f / w);
        const int sy = std::min(H - 1, int(uint32_t(y - top) * step >> 16));
        const uint16_t *row = m.over + sy * W;
        const unsigned solid = unsigned(std::min(1.f, t * 3) * 32);
        uint32_t at = cut * step;
        for (int x = left + cut; x < right - cut; ++x, at += step) {
            uint16_t p = row[std::min<uint32_t>(at >> 16, W - 1)];
            out[x] = solid >= 32 ? p : blend565(out[x], p, solid);
        }
        return;
    }
    default:
        return;
    }
}
