---
id: K-003
kind: decision
title: "Each dashboard has its own wake slots; global periods slow them all (slowest wins)"
area: [power-sleep, digests, tooling]
status: active
supersedes: []
superseded_by:
created: 2027-01-01
cites:
  - path: src/schedule.h
    symbol: Schedule::slotAt
  - path: src/schedule.h
    symbol: Schedule::feedDue
  - path: tools/wake_schedule.py
    symbol: slot
  - path: src/refresh.cpp
    symbol: refreshDashboard
---

**Fact:** `wake_schedule.json` gives every dashboard (weather included) its own
`interval_minutes` on one grid: slots at `anchor_minute + k * interval` from
each local midnight, so a digest at a multiple of weather's interval shares
weather's wakes. Inside a `global_periods` range each dashboard uses
`max(own, period)`, overlapping periods take the slowest, and 0 is quiet (no
timed fetches or retries). The device sleeps until the next slot of any
dashboard and `refreshDashboard` fetches only the due ones (`feedDue`: a slot
since the last fetch, or the feed failed, or a forced refresh). Chosen by the
user on 2027-01-01, replacing weather-only wakes with digest "targets".

`tools/wake_schedule.py` re-implements `inWindow`/`slotAt` to print the
wakes-per-day estimate and validate the config; the defaults give 66 wakes a
day in both (`tests/schedule_test.cpp`, `tests/wake_schedule_test.py`).

**Why it matters:** a change to the slot rules in `schedule.h` must be made in
the Python mirror too, or the build's estimate and warnings become wrong
silently. OLD DATA limits come from `Schedule::staleAfter` (twice the wait to
the next slot, at least 3 h); a fixed limit would flag data during slow or
quiet periods. Intervals that are not multiples of weather's add wakes.

**Rejected:** weather as the only clock with digests fetched at the closest
weather wake (couldn't express per-dashboard quiet hours or faster digests);
fastest-wins for overlapping periods (would let a period undo a quiet setting).
