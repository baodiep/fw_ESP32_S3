#pragma once
#include "desk.h"

// Firmware update over Wi-Fi into the other OTA slot. Two sources feed the
// same writer: the release feed (update.json on GitHub Releases) and a file
// uploaded from a browser on the same network while the Update page is open.
// The bootloader rolls back unless the new firmware calls confirm().
namespace ota {
// Marks the running firmware good. Call once it has run for a while.
void confirm();
// Both run in the background; the state shows in snapshot().
void check();
void install();
// The upload page listens only while the Update page is open.
void serve(bool on);
unsigned revision();
void snapshot(desk::UpdateView &view);
} // namespace ota
