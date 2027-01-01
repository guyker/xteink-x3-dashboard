---
id: K-005
kind: trap
title: "ESPN match seed is not an ATP world rank"
area: [digests]
status: active
created: 2027-01-01
reviewed: 2027-01-01
cites:
  - path: tools/tennis_digest.py
    symbol: rank_of
---

**Fact:** ESPN's match field `curatedRank.current` can be the tournament seed. In
Brisbane's 2026 semifinal it was `1` for Daniil Medvedev, matching the seed in
the match notes; ESPN's ATP snapshot for that week had him No. 12. Use the
rankings snapshot for world ranks, as `rank_of` does.

**Why it matters:** Using the seed as a world rank gives misleading upset
labels and biases which matches the digest highlights.
