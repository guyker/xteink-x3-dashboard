---
id: K-001
kind: constraint
title: "GPIO13 must stay HIGH through deep sleep on the X3"
area: [power-sleep, firmware]
status: active
supersedes: []
superseded_by:
created: 2026-12-29
cites:
  - path: src/config.h
    symbol: PIN_POWER_LATCH
  - path: src/config.h
    symbol: X3_HOLD_POWER_LATCH
  - path: src/main.cpp
    symbol: holdPowerLatchAwake
  - path: src/main.cpp
    symbol: holdPowerLatchAsleep
  - path: lib/BoardConfig/include/BoardConfig.h
    symbol: XTEINK_X3
---

**Fact:** On one physical X3 on battery, firmware that left GPIO13 undriven
(commit 10f3a5e) went to deep sleep and then behaved as if powered off: no
timer refresh after more than 15 minutes, and Power cold-booted it (reset
reason 1, wake cause 0, RTC memory lost, `Starting...` screen). Builds that
drive GPIO13 HIGH at boot and hold it with `gpio_hold_en` and
`gpio_deep_sleep_hold_en` before `esp_deep_sleep_start` timer-woke on battery
with a deep-sleep reset (reason 8) and retained RTC memory, and Power gave a
quick GPIO wake (cause 7). The vendored FreeInk X4 profile documents GPIO13 as
the battery MOSFET latch (LOW = battery power-off); its `XTEINK_X3` profile
calls GPIO13 the SD-card rail and says the factory firmware drives it LOW
before sleep. Inferred: on the X3, GPIO13 is a battery latch (and probably
powers the SD card too). The factory firmware's LOW-in-sleep fits this: its
"sleep" is a power-off that Power cold-boots. The X3 schematic hasn't been
seen, and the hold's effect on sleep current is unmeasured (the X4 draws about
3–4 mA with it held).

**Why it matters:** Removing the hold, or driving GPIO13 LOW (for example to
power down an SD card after use or before sleep), turns every deep sleep on
battery into a power-off: timer refreshes stop, RTC-retained dashboards are
lost, and Power does a full boot. QEMU doesn't model GPIO13, so only a battery
run on hardware shows the difference.
