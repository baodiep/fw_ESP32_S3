#pragma once
#include "desk.h"
namespace net {
void setup();
bool connected();
bool configured();
bool clockSet();
int ask(char *pcm, int bytes, char *result, int capacity);
// Wi-Fi page. Scans and joins run in the background; revision() changes
// whenever anything below changes, so the UI only copies on demand.
unsigned revision();
bool scan();
bool join(const char *ssid, const char *password);
void snapshot(desk::WifiView &view);
} // namespace net
