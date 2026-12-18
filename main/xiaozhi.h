#pragma once
#include "desk.h"
#include <cstdint>
#include <functional>

// Xiaozhi cloud (xiaozhi.me): OTA check for activation and the WebSocket
// address, then one WebSocket session per question in manual listen mode.
namespace xz {
enum class Result { Ok, NeedCode, Failed };
// Starts the background activation check. Call after net::setup().
void start();
// The check runs only while Xiaozhi is the selected protocol.
void enable(bool on);
desk::Assistant status();
// Changes whenever status, activation code or transcript change.
unsigned revision();
void snapshot(desk::Talk &talk);
// Sends 16 kHz mono PCM and hands the spoken answer, decoded to 16 kHz mono,
// to `sink` as it arrives. `sink` returns false to stop; so does `cancelled`.
Result talk(const int16_t *pcm, int samples, const std::function<bool(const int16_t *, int)> &sink,
            const std::function<bool()> &cancelled);
} // namespace xz
