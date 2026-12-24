#pragma once
#include "desk.h"
namespace board {
bool init();
bool audio();
bool capture(void *data, int bytes);
bool play(void *data, int bytes);
bool held();
desk::Key touch(desk::Page page);
// Where the finger was in the last touch() call; false when lifted.
bool finger(int &x, int &y);
void volume(int value);
void brightness(int value);
void show(const desk::Screen &);
} // namespace board
