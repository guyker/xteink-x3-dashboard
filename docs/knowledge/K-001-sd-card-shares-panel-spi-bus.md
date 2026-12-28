---
id: K-001
kind: constraint
title: "The microSD card shares the panel's SPI bus; use it only from the loop task"
area: [firmware, display, retained-data]
status: active
supersedes: []
superseded_by:
created: 2026-12-28
cites:
  - path: lib/BoardConfig/include/BoardConfig.h
    symbol: BoardConfig::XTEINK_X3
  - path: lib/FreeInkDisplay/src/bus/EpdBus.cpp
    symbol: EpdBus::begin, EpdBus::readHalfDuplex
  - path: src/storage.cpp
    symbol: Storage::mountCard, Storage::releaseBus
  - path: src/main.cpp
    symbol: setup, enterDeepSleep
---

**Fact:** On the X3 the microSD card is in SPI mode on the panel's SCK 8 and
MOSI 10, with its own MISO 7, CS 12 and power switch GPIO13 (active-high).
These pins are from FreeInk's `XTEINK_X3` profile and the eink-qemu X3
machine, and a card mounted on a physical UC8279 X3 on them (2026-12-28).

`EpdBus::begin` starts the global `SPI` without MISO, and
`EpdBus::readHalfDuplex` ends and restarts it the same way. Arduino's
`SD.begin()` reuses a bus that is already running, so it would run without
MISO. `Storage::mountCard` therefore restarts `SPI` with MISO 7 first, and
`Storage::releaseBus` restarts it as the panel expects.

`showCanvas()` runs outside `dashboardMutex`, while the `dashboard-fetch`
worker may still be running. So `Storage::load` runs in `setup()` before the
worker starts, and `Storage::save` runs in `enterDeepSleep()`, after the
worker has finished.

**Why it matters:** if the card is used from the worker or during a panel
refresh, panel and card transfers interleave, or a panel read detaches MISO
mid-transfer. The likely result is a failed or garbled full refresh (the only
output) or a corrupted state file. If SD code mounts without restarting the
bus, every card read returns 0xFF. The card is powered only during a session
(`Storage::mountCard` HIGH, `Storage::releaseBus` LOW), unlike the factory
firmware, which reportedly keeps it on while awake. FreeInk notes that an
unpowered card can hold the shared lines low; if panel refreshes fail after a
card session on hardware, check this first. Any new card user needs a bus mutex around panel
begin/refresh/read and card sessions, or the same loop-task-only rule.
