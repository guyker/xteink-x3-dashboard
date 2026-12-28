---
name: add-dashboard-view
description: >-
  Add, remove or substantially change an X3 dashboard view (like Sport, Surf or
  Trends) that shows data from a published digest. Covers the report header and
  parser, the RTC snapshot, the drawing module, main.cpp wiring (fetch, publish,
  draw, save/restore), navigation, the digest script, tests and docs. Use for
  "add a new dashboard/page/screen/view", "show X on the device", or removing
  a dashboard.
---

# Add a dashboard view

Copy the closest existing view; Trends is the newest and simplest. Read it
end to end before writing code: `src/trends.h`, `src/trends_view.h`,
`src/trends_view.cpp`, `tools/trends_digest.py`, `tests/trends_test.cpp`,
`tests/trends_digest_test.py`, and the `Trends` hits in `src/main.cpp`.

## Data path (keep it)

`tools/<name>_digest.py` (GitHub Actions, hourly) → `<name>.json` on GitHub Pages
→ `refresh<Name>()` in the FreeRTOS worker → `<Name>::parse` → `Dashboard::<name>`
→ `publishDashboard()` (mutex) → `draw<Name>View()` on the main loop → RTC
snapshot before deep sleep. The device never calls third-party APIs for these
views; the digest does the heavy work and emits a small flat JSON object.

## Checklist

1. **Report header `src/<name>.h`** (host-testable: only `<stdint.h>`, `<string.h>`,
   `<stdio.h>`, `<stdlib.h>` and other `src/*.h` helpers; no Arduino).
   - `struct Report` of fixed-size `char[]` and integer fields only, with
     `int64_t generated`, `int64_t fetchedAt` and `uint8_t available`. It must be
     trivially copyable (`RetainedValue::Snapshot` asserts this).
   - Size constants sized to what the screen can show, mirrored in the digest script.
   - `parse(const char *json, Report &)`: bounded copies, rejects a wrong `"v"`,
     tolerates missing optional keys so older digests still parse.
   - `valid(const Report &)`: every string NUL-terminated, every enum in range.
     It runs on restored RTC bytes, so treat them as untrusted.
   - Reuse `Sport::due`, `Sport::stale`/`dataTime`, `Sport::Problem` and
     `Sport::problemFor`; don't add another fetch rule.
2. **RTC budget.** ESP32-C3 RTC memory is 8 KB for *all* snapshots
   (`Retained::Snapshot` ≤ 6144, `Sport::Snapshot` ≤ 1408, `Surf::Snapshot` ≤ 800,
   plus Trends, feed problems, navigation). Add a
   `static_assert(sizeof(...) <= N, "...")` and check that the build still links.
   Shrink the report before you raise any budget.
3. **View `src/<name>_view.h/.cpp`**: `namespace <Name>View { struct Fonts {...};
   void draw(Adafruit_GFX &g, const <Name>::Report &, Sport::Problem, const Fonts &,
   int64_t now, int offset); }`. Don't include `main.cpp` state. `now` is 0 when the
   clock is unknown. Draw an explicit empty/error state from `Sport::Problem`
   and a stale marker; never show nothing.
   The canvas is 1-bit landscape (black = 0); `drawTopBar` owns the top strip.
4. **`src/main.cpp` wiring**: copy every `Trends` site:
   - `#ifndef X3_<NAME>_URL` / `#define` next to the other digest URLs;
   - a field in `FeedProblems` (update the `NoNetwork` initializer in
     `refreshDashboard` and the `<= Sport::Problem::BadData` check in `setup()`);
   - `Dashboard::<name>` member;
   - `RTC_NOINIT_ATTR static RetainedValue::NoInit<...> <name>Storage;` plus its
     reference. **Never** declare a bare `RTC_NOINIT_ATTR` of a type that has
     default member initializers; it's reset at every boot;
   - `refresh<Name>()` that follows `refreshTrends()` exactly (honor `forceRefresh`,
     `Sport::due`, keep the previous report on failure, set `fetchedAt` only with
     a valid clock, publish in both paths), called from `refreshDashboard`
     after the other digests. Never touch the weather retry ladder;
   - save in the sleep path under `dashboardMutex`; restore in `setup()` only on
     `deepWake`, and only if `valid()` passes, otherwise `= {}`; add it to the
     wake log line and the "no cached content" check;
   - `draw<Name>View()`, a `drawView()` case and a `viewName()` case.
5. **Navigation `src/navigation.h`**: append to `View` (don't renumber; the
   retained `Navigation::State` stores the raw value), extend `OTHER_VIEWS`,
   and update `valid()`'s upper bound. Update `tests/navigation_test.cpp`.
6. **Digest and publishing**: use the `add-digest-feed` skill.
7. **Tests** (a new dashboard is a major feature, so keep these focused):
   `tests/<name>_test.cpp` for parse, old-digest compatibility and `valid`
   rejecting corrupted bytes, and `tests/<name>_digest_test.py` for the
   selection rules. Smaller later changes to the view need no new tests (see
   the Testing policy in `AGENTS.md`).
8. **Docs**: README (Navigation list and a dashboard section), the AGENTS.md code
   map, and the workflow header comment.
9. **Validate** with the `build-and-test` skill, then capture the new view in
   the emulator (`tools/x3.ps1 capture <name>`, where `<name>` is its
   `viewName()`; see `capture-screens`) and inspect the PNG. Say that drawing
   was not checked on the panel unless the user confirms it was.

## Traps

- Any change to a retained struct's size changes its magic, so the first wake
  after a flash drops it. That's expected; don't add migration code.
- Shared state: the worker writes `refreshData`; the loop draws `dashboard`
  while holding `dashboardMutex`. Data moves from one to the other only under
  that mutex, through `publishDashboard()` and at the end of `refreshTask()`.
- Each Pages deploy replaces the whole site. A new JSON file must be built
  in the existing workflow, not a new one.
