#pragma once
#include "schedule.h"
namespace storage {
bool load(desk::Schedule &schedule);
bool commit(desk::Schedule &schedule);
} // namespace storage
