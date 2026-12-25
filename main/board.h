#pragma once
#include "stage.h"
#include <cstddef>
namespace board {
bool init();
bool audio();
bool capture(void *data, int bytes);
bool play(void *data, int bytes);
bool held();
// Where the finger is, in the picture shown last; false when lifted.
bool finger(int &x, int &y);
const unsigned char *font(size_t &length);
void volume(int value);
void brightness(int value);
// `turn` counts quarter turns: 0 and 2 landscape, 1 and 3 portrait.
void show(const uint16_t *frame, int turn, bool all);
void present(const Motion &motion, int turn);
} // namespace board
