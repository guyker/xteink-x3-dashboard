#pragma once

#include "dashboard.h"
#include "retained_dashboard.h"
#include "retained_value.h"

// Local time of the last successful weather fetch, retained beside the snapshot.
struct WeatherFetchTime {
  char local[17];
};

// Each takes the RTC snapshots it reads or writes (declared in main.cpp).
void saveRetainedDashboard(const Dashboard &data, Retained::Snapshot &retainedSnapshot,
                           RetainedValue::Snapshot<WeatherFetchTime> &weatherFetchSnapshot);
bool restoreRetainedDashboard(Dashboard &data, Retained::Snapshot &retainedSnapshot,
                              RetainedValue::Snapshot<WeatherFetchTime> &weatherFetchSnapshot);
