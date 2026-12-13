#pragma once
namespace net {
void setup();
bool connected();
bool configured();
bool clockSet();
int ask(char *pcm, int bytes, char *result, int capacity);
} // namespace net
