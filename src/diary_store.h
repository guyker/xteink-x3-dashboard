#pragma once

#include "battery.h"
#include "diary.h"

namespace DiaryStore {
void begin(bool deepWake, bool timer, bool power, bool abnormal);
void opened(Navigation::View view);
void draw(const Battery::Reading &battery, const Diary::Session &session);
void finish(const Battery::Reading &battery, const Diary::Session &session);
void pollExport(const Battery::Reading &battery, const Diary::Session &session);
}
