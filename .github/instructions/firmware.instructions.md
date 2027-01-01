---
applyTo: "src/**"
---

# Firmware rules (ESP32-C3, Arduino, Xteink X3)

- **Concurrency.** Refresh runs in the `dashboard-fetch` FreeRTOS task
  (`refresh.cpp`) on `refreshData`. The main loop draws from `dashboard` while holding
  `dashboardMutex`, so drawing must stay fast and must never fetch or wait. The
  worker copies its data into `dashboard` only under that mutex: through
  `publishDashboard()` after each feed, and once more at the end of
  `refreshTask()` with the fetch status. Any new shared field must follow that
  path; shared globals are declared only in `app_state.h`. The button task
  talks to the loop only through `buttonQueue`.
- **Retained data.** Everything kept across deep sleep is a bounded,
  trivially copyable, checksummed snapshot (`RetainedValue::Snapshot`,
  `Retained::Snapshot`, `Sport::Snapshot`, `Surf::Snapshot`). Declare
  `RTC_NOINIT_ATTR` storage only through `RetainedValue::NoInit<...>`. Restore
  only on a deep-sleep wake and only after `valid()`. RTC memory totals 8 KB:
  keep the `static_assert` size budgets and shrink data before raising one.
- **Memory.** No heap growth on the refresh path beyond what exists. Prefer
  fixed `char[]` buffers and `snprintf` over `String` in new code
  (the weather models in `dashboard.h` already use `String`; don't spread it
  into other headers). The worker stack is 12 KB, so avoid large locals there.
- **Testability.** Put new logic in a host-testable `src/<area>.h` (only
  standard C/C++ headers and other such helpers; no `Arduino.h`, `WiFi`,
  `Serial`), and keep the `.cpp` files as wiring and drawing. Add tests in
  `tests/<area>_test.cpp` only for major features or core rules (see the
  Testing policy in `AGENTS.md`).
- **Behavior to preserve** unless the task says otherwise: stale-data
  markers, full-screen refresh only, the per-dashboard intervals, global
  periods and retry ladder configured in `wake_schedule.json` (fetch only the
  dashboards due, `Schedule::feedDue`), and the boot/timer/Power plan in
  `wake_plan.h`.
- **Drawing.** The canvas (`draw_common.h`) is 1-bit landscape.
  `landscape.h` maps it to the panel, `drawTopBar` is shared by every view,
  and every view has a row in the `VIEWS` table in `views.cpp`. Digest views
  live in their `*_view.cpp`, taking the canvas and fonts as arguments; the
  weather screens share `weather_screens.h`. Use fonts through `fonts.h` only:
  the font headers define their data per file, so a second include stores a
  second copy in Flash.
- **Files.** One responsibility per `.cpp`, with a short header comment saying
  what it owns. Functions used by another file are declared in that file's
  header (default arguments go only there); everything else stays `static`.
- **Generated headers** (`large_digits.h`, `sport_digits.h`, `hebrew_font.h`,
  `event_icons.h`, `weather_codes_generated.h`): don't edit them; use the
  `regenerate-assets` skill. `lib/` is vendored FreeInk code: change it only
  when the task requires it, and note the deviation from the pinned commit.
- **Hardware claims.** GPIO, ADC thresholds, panel commands, rotation and
  wake changes need physical validation; see the `hardware-safety` skill.
- **Style.** C++20 (`-std=gnu++2a`), two-space indent, `namespace Area {}`
  with `inline` functions in headers, `constexpr` constants, comments only
  where the reason isn't obvious. Log with `Serial.printf("Area: ...")`.
