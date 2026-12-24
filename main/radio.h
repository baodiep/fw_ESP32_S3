#pragma once
#include "desk.h"
#include <cstdint>

// Internet radio. One task downloads and decodes into a buffer in PSRAM;
// the speaker task pulls from it, so it stays the only writer to I2S.
namespace radio {
// The station to keep playing, or -1. It reconnects by itself. False when
// the player cannot start.
bool play(int station);
// Pauses while the microphone, an answer, an alarm or an update needs the
// network, memory or speaker, and picks the station up again afterwards.
void hold(bool on);
// Fills `out` with 16 kHz mono; false while there is nothing to play.
bool pull(int16_t *out, int samples);
unsigned revision();
void snapshot(desk::RadioView &view);
} // namespace radio
