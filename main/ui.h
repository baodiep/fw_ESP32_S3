#pragma once
#include "desk.h"
// Every page is written once, in ui.cpp, and used three ways: to draw it, to
// find what a finger is on, and to let the tests walk over all touch areas.
struct Zone {
    desk::Key key{};
    int x{}, y{}, w{}, h{};
    bool has(int px, int py) const { return px >= x && py >= y && px < x + w && py < y + h; }
};
// Draws the visible page in the screen's own orientation, as big-endian RGB565.
// Returns how many captions did not fit their place (0 in a correct layout).
int draw(const desk::Screen &screen, const uint16_t *wall, uint16_t *pixels, const unsigned char *font,
         size_t length);
void paintWall(uint16_t *pixels, int width, int height, bool light);
Zone find(const desk::Screen &screen, int x, int y);
bool spot(const desk::Screen &screen, desk::Key key, Zone &zone);
void walk(const desk::Screen &screen, void (*visit)(const Zone &, void *), void *context);
// The app tile inside the zone of a launcher icon.
constexpr int tileSize = 54;
