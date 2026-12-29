---
id: K-002
kind: decision
title: "microSD storage is postponed; the prototype is on its own branch"
area: [retained-data, power-sleep, firmware]
status: active
supersedes: []
superseded_by:
created: 2026-12-29
cites:
  - path: src/config.h
    symbol: PIN_POWER_LATCH
---

**Fact:** Keeping the retained dashboards on the microSD card (so a cold boot
restores them, marked stale) was prototyped and then postponed on 2026-12-29.
The work is on branch `guy-keren-cwxrd-sd-card-storage-feasibility` (pushed to
origin, based on 10f3a5e, before the K-001 latch fix). It adds `X3_STORAGE`,
`src/storage.cpp`, `src/storage.h`, `src/storage_format.h` with
`tests/storage_format_test.cpp`, README and AGENTS.md notes, and its own
knowledge entry, also numbered K-001, on sharing the panel's SPI bus (card on
SCK 8, MOSI 10, MISO 7, CS 12; use it only from the loop task, mount after
restarting `SPI` with MISO). A card mounted and saved on one physical X3, but
that image was slow and restarted occasionally; the cause wasn't found.

Its last commit (669d759) drives GPIO13 LOW after every card session, which
K-001 forbids. Inferred: that cut the battery latch and may explain the
restarts.

**Why it matters:** before reusing the branch, rebase it onto main and:
keep GPIO13 HIGH always (use `PIN_POWER_LATCH`, drop `PIN_SD_POWER`; deselect
the card with CS 12 HIGH instead of cutting its power); renumber its knowledge
entry; then retest speed, restarts, Power quick wakes and a cold-boot restore
on battery. Because the latch also keeps the card powered in sleep, measure
sleep current with and without a card; a card session is estimated (not
measured) to cost far less per wake than a Wi-Fi refresh.

**Rejected:** shipping it now: the hardware issues above were unresolved and
the latch fix had to land first.
