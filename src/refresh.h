#pragma once

#include <stdint.h>
#include "dashboard.h"
#include "schedule.h"

void markDashboardStale(Dashboard &data);
void recordRefresh(Schedule::Status status, FetchStatus &fetch, int offset);
uint64_t sleepSeconds(bool refreshed);
void refreshTask(void *);
