#pragma once
#include "info.h"

// Fetches the weather and the prices while their pages are open.
namespace feed {
// Call on every loop with what is on screen; starts a download when the data
// is old, or at once after refresh().
void tick(bool weather, int city, bool money);
void refresh();
unsigned revision();
void snapshot(info::Weather &weather, info::Money &money);
} // namespace feed
