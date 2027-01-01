---
id: K-004
kind: trap
title: "Arduino function-like macros (degrees, radians, sq, bit...) silently replace local names"
area: [firmware, display]
status: active
supersedes: []
superseded_by:
created: 2027-01-01
cites:
  - path: src/hourly_screen.cpp
    symbol: drawSummary
---

**Fact:** Arduino-ESP32's `Arduino.h` defines function-like macros such as
`degrees(rad)` (`rad * RAD_TO_DEG`), `radians`, `sq`, `constrain`, `bit`,
`word`, `lowByte`/`highByte` and `bitRead`/`bitSet` (`min`/`max`/`round`/`abs`
are `_`-prefixed there and come from the STL). A local lambda named `degrees` in `drawSummary` compiled without any
warning, but every call `degrees(lowC)` expanded to `lowC * 57.3`: the summary
line measured 1743 px instead of about 300 px and was dropped because it
didn't fit. A name is only replaced when it is followed by `(`, so the
declaration compiled and only the calls were wrong. Host `g++` tests don't
include `Arduino.h` and can't catch it.

**Why it matters:** The failure is a wrong number, not a build error, and in
drawing code it shows up as a missing or misplaced element. Don't name
functions, lambdas or variables that are called like functions after Arduino
macros in `.cpp` files that include Arduino headers; if a width or position
is absurd, check for a macro clash first.
