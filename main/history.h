#pragma once
#include <cstddef>
namespace history {
void init();
bool enabled();
bool command(const char *line);
void remember(const char *json, size_t size);
} // namespace history
