#pragma once
#include "desk.h"
namespace storage {
bool load(desk::Schedule &schedule);
bool commit(desk::Schedule &schedule);
// Screen rest and game record. Defaults are kept when nothing valid is saved.
void loadExtras(desk::Extras &extras);
bool saveExtras(const desk::Extras &extras);
} // namespace storage
