// State shared by setup()/loop() (main.cpp), the dashboard-fetch worker
// (refresh.cpp) and the drawing code. It is defined in main.cpp; everything
// else in main.cpp is private to it.
//
// Locking: the worker fills refreshData without a lock and copies it into
// dashboard under dashboardMutex (publishDashboard and the end of refreshTask).
// The loop reads dashboard and draws only while holding dashboardMutex.
#pragma once

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include "dashboard.h"
#include "diary.h"

extern SemaphoreHandle_t dashboardMutex;
extern Dashboard dashboard;              // Shown data; guarded by dashboardMutex.
extern Dashboard refreshData;            // The worker's copy while it fetches.
extern uint32_t dashboardGeneration;     // Bumped on every publish; guarded.
extern bool refreshComplete;             // The worker finished; guarded.
extern bool forceRefresh;                // Boot or Power: fetch every dashboard now.
// Refresh outcome, kept across sleep; reset on power-up.
extern FetchStatus fetchState;
extern Diary::Session diarySession;        // Worker writes under dashboardMutex.
// Local time minus UTC in minutes, kept across sleep. The refresh worker writes
// it under dashboardMutex; drawing reads it while holding the mutex.
