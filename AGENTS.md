# Project instructions

This repository contains an Arduino/ESP32-C3 dashboard for the Xteink X3.
Read `README.md` for setup, execution, hardware cautions, and the current
behavior. Inspect the source before relying on documentation: hardware
behavior has only been partially validated on one X3.

## Code map

Arduino and ESP-IDF code lives in `.cpp` files (each starts with a comment
saying what it owns) and their headers. Host-testable rules are header-only
`src/<area>.h` files without Arduino includes (under "Logic and digests").

App and platform:

- `src/main.cpp`: `setup()` (wake plan, restoring the RTC snapshots, starting
  the button and refresh tasks), `loop()` (draw under the mutex, then deep
  sleep), button sampling, the BQ27220 read, the GPIO13 power-latch hold
  (`X3_HOLD_POWER_LATCH`, never drive it LOW) and `enterDeepSleep`. It defines the shared state and owns the
  `RTC_NOINIT_ATTR` snapshots and the loop's private flags.
- `src/app_state.h`: the state shared by `main.cpp`, the refresh worker and
  drawing (`dashboard`, `refreshData`, `dashboardMutex`,
  `dashboardGeneration`, `refreshComplete`, `forceRefresh` and `fetchState`),
  with the locking rule.
- `src/config.h`: pins, `X3_*` build options with their defaults, location
  and feed URLs.
- `src/dashboard.h`: the data models (`WeatherReport`, `HourlyReport`,
  `AirReport`, `FetchStatus`, `FeedProblems`, `Dashboard`).
- `src/refresh.h`, `src/refresh.cpp`: the `dashboard-fetch` worker
  (`refreshTask` → `refreshDashboard` → weather, hourly, air, Hebcal, then
  `refreshDigest` for Sport/Surf/Trends/Prediction/Markets/Tech/WSL), `publishDashboard`, the retry
  ladder (`recordRefresh`, `fetchFailures`) and `sleepSeconds`.
- `src/weather_fetch.h`, `src/weather_fetch.cpp`: `fetchUrl` (HTTPS, the
  clock from the Date header), `connectNetwork`, the `String`-based JSON
  helpers, `parseWeather`/`parseHourly` and
  `fetchWeather`/`fetchHourly`/`fetchAir`/`fetchEvents`.
- `src/retained_weather.h`, `src/retained_weather.cpp`: weather/hourly
  conversion to and from the `Retained::Snapshot` (`saveRetainedDashboard`,
  `restoreRetainedDashboard`).
- `src/display.h`, `src/display.cpp`: controller detection, `showCanvas` (full
  refresh) and the retry rule after a failed refresh.

Drawing (all on the shared `canvas`):

- `src/views.h`, `src/views.cpp`: the view table (one row per
  `Navigation::View`: name and draw function), `drawView`, `viewName` and the
  Sport/Surf/Trends/Prediction/Markets/Tech wrappers.
- `src/draw_common.h`, `src/draw_common.cpp`: `canvas`, text and temperature
  helpers, fetch-status and stale badges, the moon disc, `utcOffset`, dates.
- `src/fonts.h`, `src/fonts.cpp`: the only copy of each FreeSans font and
  HebrewSans; include `fonts.h`, never the font headers.
- `src/icons.h`, `src/icons.cpp`: weather, event, outdoor, sun-event and
  mini icons.
- `src/weather_screens.h`: the internal header of the weather screens: shared
  layout constants and the functions one screen file calls in another.
- `src/top_bar.cpp`: `drawTopBar`/`drawHeader` (title, date or Hebrew text,
  weekend glyph, fetch status, battery, moon).
- `src/weather_view.cpp`: the main weather screen (`drawDashboard`: hero,
  band, chart title and legend) and `drawOutsideView`.
- `src/weather_panels.cpp`: outside panel, alert bar, day and poster cards,
  condition tiles and the middle band.
- `src/timeline_chart.cpp`: `drawTimeline`, the 32-hour chart.
- `src/hourly_screen.cpp`: `drawHourlyView`, the Next 32 hours screen.

Logic and digests:

- `src/hourly_view.h`: hourly chart helpers (rain/speed validity, wind
  scale, contiguous hazard windows).
- `src/weather_codes.h`: WMO weather-code families and lookup. The table is
  `src/weather_codes_generated.h` (git-ignored), generated from
  `weather_code_descriptions.json` by `tools/weather_codes.py` through the
  PlatformIO pre-script `tools/generate-weather-codes-pio.py`.
  `tools/surf_digest.py` reads the same JSON.
- `src/navigation.h`: button ADC decoding, debouncing, and navigation
  (Next: main dashboard; Previous: Outside/32-hour/Surf; Back/Confirm: Sport/Trends/Prediction/Markets/Tech/WSL).
- `src/sport.h`: ATP digest report, flat JSON parsing, the hourly fetch rule,
  date/countdown text and its RTC snapshot.
- `src/sport_view.h`, `src/sport_view.cpp`: Sport dashboard drawing; takes the
  canvas and fonts, independent of `main.cpp`.
- `src/sport_digits.h`: generated 60 px numbers; see `tools/generate-large-digits.py`.
- `tools/tennis_digest.py`, `.github/workflows/tennis-digest.yml`: build the
  digest from ESPN and publish it hourly to GitHub Pages.
- `src/surf.h`: surf digest report, parsing, icon ids and its RTC snapshot
  (fetched at its own slots, `Schedule::feedDue`; `dashboards.surf` in `wake_schedule.json`).
- `src/surf_view.h`, `src/surf_view.cpp`: Surf dashboard drawing (24-hour
  rail, five icon slots, best spots); independent of `main.cpp`.
- `tools/surf_digest.py`: builds `surf.json` from Open-Meteo: Hilton series,
  fixed/alert icon rules and the best-spot ranking. The same workflow publishes
  it with `tennis.json`, because each Pages deploy replaces the whole site.
- `src/trends.h`, `src/trends_view.h`, `src/trends_view.cpp`: bounded Google
  Trends digest parsing, retained report and drawing (three Google
  searches per country with kind/searches/age icons, the top search's headline,
  volume bars, momentum marks, shared-search rings, a kind tally and earlier
  #1s; the digest's Bluesky trend is ignored).
- `tools/trends_digest.py`: selects the three top drawable Google US/Israel
  searches (start time, guessed kind, lead headline) and one eligible Bluesky
  trend, with history from `trends-state.json`; the Pages workflow publishes
  `trends.json` and the state.
- `tools/prediction_digest.py`, `tools/prediction_config.json`, `src/prediction.h`,
  `src/prediction_view.cpp`: hourly `prediction.json` from Polymarket and
  Kalshi (four rows: `mine` from the config's topics, the rest hot on any
  topic; topic codes and icons fixed in `Prediction::TOPIC_LABELS` and
  `PredictionView::icon`), bounded parsing and RTC retention, `NEW` history in
  `prediction-state.json`, and the HOT NOW / FOR YOU rows with Yes midpoint,
  bid-ask, time left, one-winner leader and runner-up, 24-hour move, traded
  amount, hot reason and a narrow chart; the biggest mover is inverted.
- `tools/markets_digest.py`, `tools/markets_prompt.txt`,
  `tools/markets_config.json`, `src/markets.h`,
  `src/markets_view.cpp`: hourly `markets.json` (Treasury, Bank of Israel,
  FRED, NY Fed, gold-api, Coin Metrics numbers; `markets-state.json`
  history). `ITEMS` is the tile catalog; the config holds the brief
  schedule, the `always` and `auto` tiles and the groups Copilot may pick
  from. At the start
  of each Israel-time brief window the `markets` workflow job asks Copilot
  CLI (`GITHUB_TOKEN`, `copilot-requests: write`, no tools) for the headline,
  bullets and tile ids; `validate()` rejects numbers not in the facts, advice
  and bad tile picks, and
  `auto_brief()` replaces rejected text (AUTO). Layout A: edition line,
  bullets with category badges, five tiles with sparklines (AI-picked tiles
  marked).
- `tools/tech_digest.py`, `tools/tech_prompt.txt`, `tools/tech_config.json`,
  `src/tech.h`, `src/tech_view.cpp`: the Tech & AI brief (`tech.json`,
  `tech-state.json`). At the start of each brief window (Morning, Evening) the
  `tech` workflow job fetches Techmeme, Hacker News, GitHub Changelog, The
  Verge AI, BBC World/Business and Globes headlines, flags watch-list names
  and asks Copilot CLI (no tools) for a lead story and two more stories of any
  topic (icon, lens dev/money/world, mark, title, text, headline ids), a mood
  and a takeaway; Python turns the ids into coverage pills (`coverage()`) and
  keeps a seven-brief mood trend in the state; `validate()` rejects numbers
  not in the headlines, advice and unknown ids, and `auto_brief()` lays out the headlines as published (AUTO).
  Between windows the brief is republished unchanged. Python also marks each
  item (`marks()`: NEW/DAY n from the state's `seen` stories via
  `mark_runs()`, the newest headline's time, a watch-list star), adds the
  nearest config `events` countdown (`next_event()`) and, on the `review` day
  (Saturday), the week in review from the state's `week` log (`week_rows()`).
  Layout: mood heat scale
  (current, previous and seven-brief range), lead across the
  screen with its lens tab under the topic disc, two story columns opened by
  their lens tabs (`</>`, rising chart, globe) and coverage pills, a black
  title band for alert stories, takeaway line; headline bold
  24/18 pt, text 18 pt.
- `tools/wsl_calendar.json`, `tools/wsl_digest.py`, `src/wsl.h`,
  `src/wsl_view.cpp`: men's Championship Tour calendar (`wsl.json`), curated
  without network collection; venue-local waiting windows, tour break or
  season overview (stops, `countries`, break mix, longest gap), upcoming stops, the Venue Guide (featured stop `g`) or a
  sourced, expiring tour alert, and a date-scaled timeline. The RTC snapshot
  stores compact date and offset pairs and only the featured stop's country
  (RTC is nearly full); the venue-local day counter uses the first midnight with
  the new offset when a window crosses a clock change. There are no live
  competition states.
- `src/diary.h`, `src/diary_store.cpp`, `src/diary_view.cpp`: local 30-day
  wake, battery and usage diary, RTC accumulator, daily NVS summaries and
  serial CSV export. The refresh worker supplies per-wake outcomes; the loop
  owns the history and does not schedule extra wakes.
- `tools/then_here_calendar.json`, `tools/then_here_digest.py`,
  `tools/then_here_laws.json`, `tools/then_here_photo.py`, `tools/then_here_photos/`, `src/then_here.h`,
  `src/then_here_store.cpp`, `src/then_here_view.cpp`: the Gazette. A daily
  digest with up to four ranked sections (curated Hebrew front page, Hebrew
  Wikipedia's date page, Knesset laws published on the date, a public-domain
  photo; `order`, Wikipedia and Knesset cached a day in
  `then-here-state.json`, an official law metadata snapshot on live API
  failure), an NVS edition cache rechecked on Sport refreshes, the photo bitmap in RAM
  (LittleFS when mounted, refetched otherwise), sections shown by time of day
  (`ThenHere::slot`) plus `Navigation::State::page` (Confirm/Back), and an
  "AND TODAY" column from the other dashboards.
- `src/data_parse.h`: JSON array, date and wind-direction helpers.
- `src/outdoor_activity.h`: next-hour forecast coverage and outdoor status rules.
- `src/insights.h`: alert-bar warnings and priority, AQI category and trend,
  rain summary, daylight text and pill-row fitting.
- `src/timeline.h`: sun days, rail darkness and chart hazard windows.
- `src/landscape.h`: landscape canvas to panel glass mapping.
- `src/wifi_config.h`: emulator default and ignored local Wi-Fi configuration.
- `lib/`: pinned FreeInk display and controller-detection sources.
- `src/retained_dashboard.h`: bounded, checksummed RTC-memory snapshot of the
  weather: forecast numbers as scaled integers at their source precision, the
  pressure history and the calendar packed into a text pool.
- `src/retained_value.h`: generic checksummed RTC snapshot; keeps the last
  shown view (`Navigation::State`) across deep sleep. Declare every
  `RTC_NOINIT_ATTR` variable through `RetainedValue::NoInit`: types with
  default member initializers are otherwise reset at boot, before `setup()`.
- `src/large_digits.h`: generated temperature font. Change
  `tools/generate-large-digits.py`, not the header; see the README.
- `src/moon.h`: moon phase, illuminated fraction and moonrise/moonset
  crossings from UTC minutes.
- `src/calendar_events.h`: Hebcal JSON parsing, US holiday rules, built-in
  notable dates, event icons and the day's event order.
- `src/weekend.h`: Friday/Saturday part of the day for the header weekend icon.
- `src/hebrew_text.h`: UTF-8 Hebrew to HebrewSans codes in visual order.
- `src/hebrew_font.h`, `src/hebrew_headline.h`, `src/hebrew_title.h`,
  `src/hebrew_small.h`, `src/hebrew_masthead.h`, `src/event_icons.h`:
  generated. Change `tools/generate-hebrew-font.py` or
  `tools/generate-event-icons.py`.
- `wake_schedule.json`: one interval (and optional active hours) per dashboard,
  global periods that override every dashboard (slowest wins, 0 = quiet, optional
  days), retry delays, the steady-weather skip and Power behavior.
  `tools/wake_schedule.py` validates it, prints the wakes-per-day estimate and
  provides the host-test generator; firmware generates the selected schedule
  under its PlatformIO build directory.
- `src/schedule.h`, `src/steady_weather.h`: per-dashboard slots (`slotAt`,
  `nextWake`, `feedDue`), quiet periods, scaled OLD DATA limits (`staleAfter`),
  HTTP Date parsing, and the conservative weather check for skipping one
  weather-only timer slot.
- `src/pressure_history.h`: rolling 24-hour pressure history kept across sleep.
- `src/battery.h`: BQ27220 registers, charge decoding and gauge fill width.
- `src/wake_plan.h`: what boot, timer and Power wakes refresh. With
  `refresh_on_power` at its default `false`, a Power wake shows the retained
  data and fetches only when no usable cache exists; `true` refreshes everything.
- `src/wifi_config.example.h`: template for `%USERPROFILE%\x3-config\wifi_config.local.h`;
  the old ignored checkout header is a migration fallback.
- `tools/device_profile.py`, `device_profile.example.json`, `src/profile_clock.h`:
  device-build inputs, isolated Wi-Fi injection and the generated offline
  time-zone rules. The stock `x3` build ignores personal inputs.
- `platformio.ini` (`x3` environment, pinned platform, C++20 flags) and
  `partitions.csv` (two 2 MB app slots).
- `tests/*_test.cpp`: standalone host-side assertion tests, one per header.
- `tests/*_digest_test.py`: unittest suites for the digest scripts;
  `tests/wake_schedule_test.py` for the schedule generator.

## Change and validation guidance

- Preserve stale-data behavior, bounded retained data, full-screen refresh,
  the refresh schedule and retry ladder, and timer/Power wake behavior unless the task explicitly changes them.
- Each dashboard has its own slots; a wake fetches only the dashboards due
  then, and global periods slow or silence all of them together. Keep the C++
  rules in `schedule.h` and their Python mirror in `tools/wake_schedule.py`
  (the estimate) in step.
- Refresh runs in a FreeRTOS worker; dashboard publication and rendering
  share a mutex. Check both paths when modifying shared state.
- X3 GPIO mappings, ADC thresholds, landscape rotation, panel commands and
  wake behavior require physical-device validation. QEMU is not proof of hardware
  compatibility or battery life.
- The default Wi-Fi network is for QEMU and has no password. Never commit
  real Wi-Fi credentials, device flash backups, or generated build artifacts.
- Build with `pio run -e x3`; run the standalone tests as described in the
  README (or the `build-and-test` skill, which also runs all Python digest
  tests). Report when hardware or emulator validation was not performed.

## Developer commands

`tools/x3.ps1` (PowerShell 7) is the single entry point. VS Code tasks
(`.vscode/tasks.json`) cover every command; Copilot prompts in
`.github/prompts/` exist for `/build`, `/test` (runs `check`), `/capture`,
`/compare` and `/size`. None of these touch a device.

- `tools/x3.ps1 build` | `test` | `check` (build then test, the default).
- `tools/x3.ps1 capture <views> [-NoBuild] [-Offline] [-Battery N]`: runs the
  build in eink-qemu (`EINK_QEMU` must point to a checkout) and saves
  `.cache/screens/<view>.png`; see the `capture-screens` skill.
- `tools/x3.ps1 emulate`: interactive emulator window.
- `tools/x3.ps1 compare -Baseline [views] -Offline` before a change, then
  `tools/x3.ps1 compare [views] -Offline` after it: per-view identical/changed
  report and `.cache/screens/diff/<view>.png`. Use it to check that a refactor
  doesn't change the screens.
- `tools/x3.ps1 size [-Top N]`: Flash, RAM and RTC use (all retained snapshots
  share RTC's 8 KB),
  the change since the last run and the largest symbols.
- `tools/x3.ps1 clean [-All]`: build output, test binaries, emulator images and
  the generated weather header (`-All`: captures and baseline too).

`tools/emulator.py` does the emulator work (QMP over TCP, serial log in
`.cache/emu/serial.log`). It finds views by the `viewName()` strings and the
serial lines `Navigation: action ... -> <View>` and `Display: rendering
<View>` / `Display: refresh call completed`: keep those stable or update the
script with them.

`tools/x3-device.ps1` is the only device entry point (`/deploy` prompt, `X3
device:` tasks, `deploy` skill): `ports`, `info`, `backup [-Full]`,
`backups`, `verify`, `flash`, `deploy [-Source main|current]`, `restore`,
`log`, `monitor`. It writes only the app at `0x10000` after checking the
image, chip, golden backup, partition table and active slot, backs up the
app slot first and asks for a typed `FLASH`/`RESTORE`. Backups and the
deploy log live in `%USERPROFILE%\x3-backups\<mac>\`.
- Do not flash, erase, change boot configuration, or restore a physical
  device without explicit authorization. A full backup and recovery plan
  should precede an authorized first flash.

## Testing policy

The focus is enhancing and maintaining the code, not growing the test suite.
This overrides general advice to add tests (or a regression test) for every
change.

- **Always run** the existing tests after a change and keep them passing.
  Update an existing test when behavior changes on purpose.
- **Add new tests only for major features or core functionality:** a new
  dashboard or digest data contract (its parser and `valid()`), a change to
  retained-data layout, the refresh schedule, wake plan or navigation rules,
  or a new digest's selection/ranking rules.
- **Don't add tests** for small features, tweaks, layout or drawing changes,
  text or threshold adjustments, refactors or routine bug fixes. Say in the
  summary that no test was added and why.
- During refactoring, rely on the existing tests as the safety net. Don't
  rewrite or delete them to fit the new structure unless the user asks.

## Skills, scoped instructions and knowledge

Skills in `.github/skills/` (Copilot loads them on demand):

- `add-dashboard-view`: checklist for adding/removing a dashboard end to end.
- `add-digest-feed`: `tools/*_digest.py` conventions and the Pages workflow.
- `x3-toolchain`: platform, core, ESP-IDF, compiler, debugger, emulator and
  CI tools with their versions, upgrade steps and vetted future tools.
- `debug-x3`: serial log lines, crash decoding, behavior triage and QEMU.
- `regenerate-assets`: commands for the generated font/icon/weather headers.
- `build-and-test`: firmware build, host C++ tests, Python tests, reporting.
- `capture-screens`: run the firmware in the emulator and inspect PNG
  screenshots of any dashboard.
- `hardware-safety`: gate before flashing or claiming hardware behavior.
- `deploy`: everything after the code: build, test, emulator check, backup,
  flash from git or an image, verify, boot log, roll back and restore.
- `github-actions-hardening`: workflow security review; imported unchanged
  from `github/awesome-copilot` (MIT) at commit `df56634`.

Scoped instructions in `.github/instructions/`: `firmware.instructions.md`
(`src/**`), `digests.instructions.md` (`tools/**`, digest tests, workflows) and
`knowledge-protocol.instructions.md`.

Durable knowledge (decisions, traps, constraints): `docs/knowledge/` (start at
`docs/knowledge/index.md`; format in its `README.md`).
