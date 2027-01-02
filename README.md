# Xteink X3 Dashboard

An ESP32-C3 e-ink dashboard for the Xteink X3, built with Arduino and
PlatformIO. Alongside the weather views, it has dashboards for the ATP tennis
tour ([Sport](#sport-dashboard-atp-tour)), surf ([Surf](#surf-dashboard-tel-aviv--hilton)),
search/social trends ([Trends](#trends-dashboard)),
[Prediction Markets](#prediction-markets-dashboard), and two AI-written
briefs: [Markets](#markets-dashboard) and [Tech & AI](#tech--ai-dashboard), plus
the [WSL Tour](#wsl-tour-dashboard) calendar, [X3's Diary](#x3s-diary), and
[Then & Here](#then--here). The screen is used in
**landscape** (792 x 528) and shows Kfar Saba, Israel weather from Open-Meteo:

- **Calendar events:** today's Jewish and Israeli days (Israel schedule from
  the [Hebcal](https://www.hebcal.com) API) and US holidays (built-in rules)
  are centered in the title row between the location and the date, after the moon. Jewish and Israeli
  days are written in Hebrew; US days in English. Up to two events are shown,
  separated by a dot, ordered: major Jewish holidays, modern Israeli days, US
  federal holidays, minor fasts, minor holidays, US observances, Rosh Chodesh.
  Up to two event icons (menorah, apple, dove, sukkah, Torah scroll, matzah,
  wheat, masks, tree, bonfire, heart, memorial candle, crescent, books, star of
  David, bouquet, Israeli or US flag, shamrock, egg, pumpkin, turkey,
  Christmas tree, fireworks, party popper, tie) are stacked between the temperature
  and the outside panel when there is room. US federal holidays use their
  calendar dates, not the observed weekday. Hebcal is fetched once per local
  date for today and the next two days (the days the screens show) and kept in
  RTC memory, so a failed fetch keeps the previous list. Without Wi-Fi, the
  last day card loses its event icons after one day and the header its events
  after three. On days without an event, the header shows that day's
  Hebrew date if it is in the retained Hebcal response. Dates roll over at
  local midnight, rather than at sunset.
- **Weekend icon:** on Friday and Saturday a glyph precedes the header text
  for the part of the day: Friday daytime, Friday evening (from 40 minutes
  before sunset), Shabbat, and Saturday night (from 40 minutes after sunset,
  an approximate Havdalah). Sunset comes from the forecast; without it, from
  the nearest forecast day, else a typical Kfar Saba sunset for the month.
  `X3_WEEKEND_ICON_SET` picks the set at build time: 1 Shabbat rhythm (dawn,
  candles, kiddush cup, stars; default), 2 Table and tradition (open book,
  candles, challah, Havdalah candle), 3 Sky clock (dawn, sunset, sun, stars),
  4 Slow weekend (coffee, lamp, open book, twilight disc), or 0 for none, e.g.
  `PLATFORMIO_BUILD_FLAGS=-DX3_WEEKEND_ICON_SET=3`.
- **Notable dates:** a built-in, offline table (Pi Day, Earth Day, the Moon
  landing, the solstices (computed for the year, in Israel time),
  Programmers' Day, Ada Lovelace Day and others in
  `Calendar::notableDate`) adds an English note after the header text. The weekend
  icon comes first, then events or the Hebrew date, then the note, which is shown
  only if it still fits, in a smaller font if needed.
- **Moon phase:** a phase disc (lit side on the right while waxing) in the
  middle of the title row, just left of the Hebrew date or the event text that
  replaces it (centered with that text), computed on the device from the forecast time
  (Meeus low-precision phase angle, about 1% accuracy). Local time is
  converted to UTC with the daylight-saving-aware offset described below.
- **Current conditions:** a vertical thermometer (filled for −5 to 45 °C,
  ticks every 10 °C, and above it a warning triangle when the feels-like
  temperature is 32 °C or more, or the severe octagon when it is freezing or
  40 °C or more), a large condition icon and
  ~100 px temperature digits at the upper left, the full Open-Meteo condition description, the temperature three hours
  ahead (▲/▼, when it differs by 2 °C or more) and a Feels / High / Low row.
  Current, daily and hourly icons share the weather catalog: drizzle, rain
  and showers have separate marks, with extra detail for freezing, heavy
  precipitation and hail on larger icons.
- **Outside panel:** a black rounded panel at the upper right with the
  next-hour verdict and reason, then next-hour rain chance, peak wind with a
  direction arrow, compass point and current gust, and current humidity.
  **Go** uses a walking figure beside a tree. A white chip after the verdict
  shows the number behind it: rain chance (Rain likely, Stay in), peak wind
  (Windy), feels-like temperature (Bring a layer, Go later) or visibility
  (Use caution); Go has none. Each metric has a small
  vertical gauge (see the Outside view below for scales and warnings), with
  the level's sign (below) inside the metric at its top right, after the
  value, when the value is high (smaller if the three metrics are crowded).
- **Alert bar:** a full-width row of alert cards at two levels. Warnings
  are light dotted cards with a black border and a black warning triangle;
  severe alerts are black cards with white text and a white octagon "stop"
  sign. Severe alerts come first, then warnings, each in priority order, with
  a `+N` card (black when it hides a severe alert) for those that do not fit.
  Severe: freezing or extreme heat, heat danger, very heavy rain, a
  downpour, fog, gusts, heavy or severe dust, unhealthy air and very high UV;
  the rest are warnings. The alerts are: temperature band (omitted when the
  panel already says **Bring a layer** for a cold band or **Go later** for a
  warm or hot one), heat stress (wet
  bulb ≥26 °C) or danger (≥28 °C), **Cooling fast** or **Warming fast** (air
  temperature forecast to change by 4 °C or more by the end of the next
  hour), storm risk (CAPE ≥1000 J/kg within six
  hours), **Pressure falling fast** (observed sea-level pressure down 3 hPa or
  more over three consecutive hourly readings), heavy rain (≥20 mm in 24 h, very heavy ≥50 mm) or a downpour
  (≥8 mm next hour), Wet, fog (visibility under 1 km) or low visibility
  (under 2 km; haze is common on the coastal plain), gusts ≥50 km/h, a dust level, poor (US AQI over 100) or unhealthy
  air (over 150), the first pollen type over its limit (grains/m³: olive 200,
  grass 50, birch and alder 100, mugwort 50, ragweed 20), UV very high (≥8)
  now or next hour (UV 6–7 is routine here and shows only on the tiles), Muggy
  (dew point ≥23 °C), **Sharav** (humidity ≤25% with feels-like ≥30 °C) or
  Dry air (humidity ≤25% otherwise) and **Air ?**. The thresholds are tuned
  for the humid coastal plain around Kfar Saba. These thresholds are dashboard heuristics,
  not official warnings. Warnings come from the latest successful update's
  next-hour outlook, which is kept across sleep. When that outlook has no
  covered hour (the current or hourly weather was not fetched, or its readings
  are incomplete), the bar says "Warnings need fresh weather data" instead of
  claiming there are none.
- **Middle band:** the 24-hour UV peak and its time, sunshine hours (today,
  or tomorrow after sunset), and US AQI with its category and a ▲/▼ trend
  when it moves by 20 or more within 18 hours. At the right, two-line cards
  for the next two days: name, maximum rain chance, high and low. When every
  alert fits on one row and ends before the day cards, the cards grow up into
  the alert row with a larger name, icon and high temperature. The tiles
  follow the same rule: those to the right of the alert row's content (pills
  or message) grow up into it, each as three taller lines: a large value, its
  category (WHO UV band, "sunshine", AQI category) and a detail (UV peak
  time, today or tomorrow, AQI ▲/▼ trend value and time), while the tiles
  beneath the alerts stay two-line at the left. The most tiles that fit grow;
  if needed, a tall tile's value drops its label onto the category line
  ("106" over "poor air", "5" over "high UV") and later-day times shorten to
  the weekday. Each tile has a vertical gauge at its left: the day's UV peak
  on a 0–11 scale (ticks at 3, 6 and 8; a warning sign from 6, the
  severe octagon from 8), sunshine as a share of daylight (tick at half) and
  AQI in six equal US AQI bands (warning over 100, severe over 150). The sign
  sits inside the tile at its top right, after the value.
  When the latest outlook has no warnings, the alert row stays
  empty (no "no warnings" text) and the tiles and cards grow into it, using
  the same shortenings if needed.
  Peak and trend times on a later day carry the weekday, such as "Sat 11:00".
  On the day cards, fog shows a cloud with fog lines beneath it. A day with
  calendar events gets a narrow column of small event icons (20 px, or 26 px
  on the taller cards) at its bottom-right corner: the first event at the
  bottom and a second stacked above it. They are the header icons reduced on
  the device; an icon drawn on a filled tile, such as the menorah, is
  inverted inside a thin frame so it stays legible.
- **32-hour timeline:** a full-width chart titled **NEXT 32 HOURS**, with hour
  labels every three hours and a solid temperature line.
  Hourly rain-chance curtains hang from the top of the chart as a striped,
  see-through rounded cloud base with staggered drops falling below it; the lowest drop
  marks the chance. Cloud cover
  rises from the floor as a dotted profile capped at 55% of the height, so the
  two rarely meet. A drop and a cloud in the right gutter mark the two scales.
  Layers stack from the night shade (background) through clouds, rain,
  pressure and temperature to the labels. The see-through layers ink separate
  pixel sets (night: odd columns of even rows; cloud: even columns of even
  rows; rain: odd rows), so where they overlap all of them stay visible. Labels
  are top-most on a subtitle-style veil that keeps a quarter of the ink beneath.
  The title row summarizes when rain is
  likely (40% or more); when the 32 hours are dry it names the first later
  forecast day with likely rain ("Dry for 32 h, rain Mon 100%"). If it fits,
  the row also shows today's daylight length and its change to tomorrow;
  otherwise it shows a key for the pressure, cloud and rain marks if it
  fits. A dotted line marks each midnight, labeled with the new day's name. The
  coming high and low and the wettest hour (0.3 mm or more)
  are labeled; the rain amount is bold like the temperatures, with a regular
  "mm". The rain label sits under its curtain when that hides no drops;
  otherwise inside the cloud bases, or below the deepest base over the drops.
  The hour
  scale directly below the chart labels every even clock hour (10, 12, 14…).
  Below the hour scale, labels show exact forecast sunrise and sunset times and estimated civil
  dawn. When both dawn and sunrise are in view, a single **Morning** label
  lists them in that order (for example, Morning **06:10, 06:38**).
  Labels use regular 12 pt text; the Morning and Sunset times are bold when
  space permits.
  The row uses a sun icon by day
  and, at night, a moon disc showing the current phase only where the moon is
  above the horizon (none when it is down all night). Behind the plot, daylight
  is white and twilight fades to or from a light gray night shade (25% black
  pixels at most). The dithered gradient uses the existing monochrome refresh
  and follows solar twilight (to/from 18° below the horizon), not cloud cover.
  The moon disc uses the configured location's time zone, including daylight
  saving time.
- **Barometric pressure:** a thin line in the same chart shows the
  **past** 24 hours of sea-level pressure (`pressure_msl`) recorded by the
  device. Its time window ends at the latest reading on the right and does
  not follow the forecast hour labels. The scale is at least 10 hPa tall,
  so normal drift stays gentle. The latest value is printed near the right
  end (moving up to four recorded hours left to stay clear of other marks),
  in the same bold size as the temperature extrema when space permits, with
  a smaller fallback. An arrow
  before it shows the three-hour tendency: ↑ rising or ↓ falling by 0.5 hPa
  or more, → steady. It needs four consecutive recorded hours. Each refresh
  replaces the current hour's value; a new hour drops the oldest. Hours
  without readings are left blank, including after a cold start or a gap of
  24 hours or more. The line joins only consecutive recorded hours, with a
  solid middle and two dashed edges. A single reading can show its value but
  not a line or chart-key swatch. History is kept in RTC memory with the dashboard.
- **Battery:** a slim battery outline with a terminal tip sits on the title
  rule, under the date and time. It fills with the state of charge reported by
  the BQ27220 fuel gauge (I2C 0x55,
  SDA GPIO20 / SCL GPIO0). The gauge is read on every boot, including cached
  Power wakes, so it is not stored in the RTC snapshot. Low-charge warnings
  appear in stages inside the battery. At 20% or less, it doubles in height,
  gets a double outline, and states the charge, for example "15% left". At 10% or
  less, it turns black and reads "Charge battery 5%". While the gauge
  reports at least +10 mA, a charging bolt appears before the date and the
  warnings are suppressed. The X3 has no charger IC, so charging is inferred
  from current. If the gauge does not answer, the plain rule is shown. Gauge
  reading and charge detection have only been checked in QEMU.

The chart marks consecutive thunderstorm, heavy rain, freezing
drizzle/rain, snow, strong gust or high dust hours with a single icon and time
bracket. All brackets share one lane above the plot, and each kind draws its
line with its own texture: solid for thunderstorms, long dashes for heavy rain,
dash-dot for ice, dots for snow, 50% gray for gusts and a diagonal hatch for
dust. Where a precipitation window overlaps a gust or dust window, the line
splits into two thinner lines, precipitation above and air below. Icons are
nudged sideways so they do not overlap. Thunderstorm and precipitation categories come from hourly weather
codes; the bolt does not predict individual lightning strikes. Strong gusts
mean at least 50 km/h. The dust marker requires at least 150 µg/m³ at both ends
of an hour in Open-Meteo's hourly modeled dust forecast, replacing the gust icon
if both apply. This is a dashboard heuristic, not a confirmed dust storm or
official warning. Missing hazard data does not imply safe conditions. The
timeline indicators do not change the next-hour outdoor verdict.

Edit [`wake_schedule.json`](wake_schedule.json) to change the wake policy, then
rebuild the firmware. PlatformIO validates the JSON, prints an estimate and
compiles it into the firmware; there is no on-device file to load or network
config to fetch. Keys starting with `_` are comments. The defaults:

```json
"anchor_minute": 2,
"global_periods": [
  {"range": "00:00-06:00", "interval_minutes": 60},
  {"range": "10:00-16:00", "interval_minutes": 30}
],
"dashboards": {
  "weather": {"interval_minutes": 15},
  "sport": {"interval_minutes": 60}, "surf": {"interval_minutes": 60},
  "trends": {"interval_minutes": 60}, "prediction": {"interval_minutes": 60},
  "markets": {"interval_minutes": 120}, "tech": {"interval_minutes": 120},
  "wsl": {"interval_minutes": 60}
}
```

**Each dashboard has its own schedule.** `dashboards.<name>.interval_minutes`
(5 to 1440) puts that dashboard's slots on a grid that restarts every local
midnight at `anchor_minute`: weather at 00:02, 00:17, 00:32..., two minutes after
Open-Meteo's 15-minute updates; an hourly digest at XX:02. The device wakes at
the next slot of any dashboard and fetches only the dashboards due then; a
timer wake with nothing due draws the cached data without Wi-Fi. An optional
`active` list limits a dashboard to local-time windows, for example
`"markets": {"interval_minutes": 120, "active": [{"range": "07:00-23:00",
"days": ["Mon", "Tue", "Wed", "Thu", "Fri"]}]}`; outside them it isn't fetched.

**Global periods override every dashboard.** Inside a `global_periods` range,
each dashboard uses the slower of its own interval and the period's, so all
of them fall onto the same, less frequent slots. Where periods overlap, the
slowest wins. `interval_minutes: 0` is a quiet period: no timed fetches at all,
and the first slot after it resumes them. To update everything only every two
hours between 03:00 and 08:30, add `{"range": "03:00-08:30", "interval_minutes":
120}`: weather and digests then wake together at 04:02, 06:02 and 08:02, and
weather returns to every 15 minutes at 08:32 (56 timer wakes a day instead of
66). Ranges may wrap past midnight (`"22:00-06:00"`, which belongs to its start
day), `"24:00"` means midnight, and an optional `days` list (`"Sun"` to `"Sat"`)
limits a period or active window to those days. The configured time zone drives
local scheduling even without a forecast. A skipped clock hour has no wake
slots; a repeated hour can have two, one for each UTC occurrence. The build
summary describes a typical week, not a daylight-saving transition day.

A dashboard faster than weather adds wakes of its own; the build prints a
warning with the count. The build also fails if weather would never refresh,
and warns for a dashboard that never does. Its summary looks like
`Wake schedule: 66 timer wakes a day; fetches a day: weather 66, sport 24, ...`,
with the range of days when weekday rules make them differ. After a refresh the
scheduler ignores slots less than two minutes away to tolerate early timer
wakes; a Power wake that only shows cached data uses a shorter margin.

A dashboard's data shows **OLD DATA** when it is older than twice the gap to
its next scheduled slot, and at least three hours, so a slower or quiet
schedule doesn't mark data as old that is simply waiting for its slot.

Forced refreshes ignore all of this: the boot refresh, and Power with
`refresh_on_power`, fetch every dashboard. A dashboard whose last fetch failed
or whose data is missing is also fetched on the next wake, not at its own slot.

The clock is set from the `Date` header of each weather reply (Hebcal replies
are CDN-cached and carry older dates, so they are ignored). Until the clock
has been set once, a successful update uses `unsynced_sleep_seconds` (900 s)
and every wake fetches everything. Retries after a failure
(`retry_minutes`) are not slowed by global periods, but none run inside a
quiet period: the retry moves to the first slot after it.

`steady_skip` can skip **one** weather-only timer slot per successful refresh,
with up to 60 minutes of planned sleep by default. It needs two recent, similar
weather observations and complete hourly readings through the replacement
wake: stable temperature, weather code, wind, cloud, UV and air quality, with
low rain risk and no precipitation or forecast hazard. Missing required readings,
sunrise, sunset, a calendar rollover or retry, an unhealthy digest, or any other
dashboard's slot at the next wake keeps that slot. This is a conservative
forecast heuristic, not a weather guarantee. A small **Steady - 1 wake skipped**
badge uses the empty margin above the header without moving existing content.
Viewing cached data with Power does not cancel the planned skip; a new refresh
rechecks from scratch. Set `steady_skip.enabled` to `false` to opt out.

Recommended intervals: **60 min** for Sport, Surf, Trends, WSL Tour and Prediction
Markets (their digests are published hourly, so faster fetches only re-read
the same file) and **120 min** for Markets and Tech (slower data and
twice-daily briefs). Keep digest intervals at multiples of weather's so they
share its wakes. For more savings, 30-minute daytime weather cuts the default
66 scheduled wakes a day to 42, before skips and retries, at the cost of less
current daytime weather; a night quiet period (for example `"01:00-06:00"`
at 0) saves about five more. Actual battery life needs a measurement on the device.

A refresh fails when Wi-Fi does not connect (**No Wi-Fi**) or when Wi-Fi is up
but the current weather cannot be fetched (**No data**); air quality or Hebcal
failing alone does not count. After a failure the device retries after the
delays in `retry_minutes` (default `1, 1, 1, 5, 5, 15, 30, 60` minutes; the
last repeats) until a refresh succeeds, then returns to the fixed minutes. The
failure count is kept across sleep and reset on power-up. The header then
shows an icon and short text, such as a
crossed-out Wi-Fi icon with "No Wi-Fi, retry 12:57" or a cloud with a cross
and "No data, retry 12:57" (or "retry in 5 min" before the clock is set). It
takes the place of the Hebrew date or event text in the header.

The shared header date and time show when the device last successfully fetched
the current weather, in Kfar Saba local time. If the device clock was not set
at that fetch, it shows "Fetch time unknown". If a refresh fails, the previous
fetch time and data are kept (the hourly data is marked `STALE`); data that
has never been fetched is shown as unavailable.

The outdoor verdict uses Open-Meteo's current weather observation time as its
reference, not the header's fetch time. It checks for
thunderstorms first, then heat (36 °C or higher), wet weather (including a
rain chance of at least 60%), wind (30 km/h or higher), and cool conditions
(below 15 °C), using feels-like temperature now and forecast air temperature
for the hour. Temperature, Wet, dust and **Air ?** pills in the alert bar
describe current conditions and can appear together:
**Freezing** (feels-like at or below 0 °C), **Cold** (above 0 to below 10 °C),
**Chilly** (10 to 15 °C inclusive), **Hot** (35 to below 40 °C), and
**Extreme heat** (40 °C or higher). This last pill describes current
conditions, not a multi-day heatwave. **Warm** (26 to below 35 °C) is an
ordinary summer day here, so it is used by the verdict but shown as no pill;
between 15 and 26 °C there is no temperature tag. These
subjective bands use the unrounded current feels-like value, not the forecast.
**Wet** means current precipitation is at least 0.1 mm or the current weather
code indicates rain; a forecast chance alone does not produce this pill.
The dust pill means modeled current dust concentration from Open-Meteo's separate
air-quality API is at least 50 µg/m³, a dashboard-specific heuristic rather
than an official health threshold. It names the level from the current hour's
value: **Light dust** (under 100), **Moderate dust** (under 200), **Heavy
dust** (under 500) or **Severe dust**; plain **Dusty** if the value is missing. It requires a valid dust timestamp no later
than, and less than one hour before, the weather timestamp. The model is not a
local sensor, and a missing dust pill does not mean the air is clean; failed
or mismatched dust data displays **Air ?** and is logged. Current US AQI and
pollen come from the same request and are used only when their timestamp
passes the same check. Smoke cannot be reliably
identified from these readings, so no Smoky pill is inferred. Air-quality data
does not change the activity verdict. These are comfort guidelines, not a safety
guarantee. Rain
chance is the highest value of the hourly buckets overlapping the next 60
minutes, not a combined probability. Condition codes at the ends of those
buckets are checked as a precaution, even if the last bucket ends slightly
beyond the next hour. Snow or fog shows **Use caution**, with rain and wind
readings still visible when the forecast covers the hour. **No outlook** means
current weather or the hourly forecast is unavailable, or that a required
next-hour reading is missing. Current AQI is fetched independently of the
verdict. A cached view keeps the last saved verdict, its original time window
and available readings, including current UV and gusts.

The **Outside, Next Hour** view gives the verdict a larger panel and labels
its local-time window, for example `12:15-13:15`. Beneath the panel, the main
dashboard's warnings appear as taller cards with labeled pictograms:
lightning (storm risk), drops (rain), streaks (strong wind or gusts), cloud and bands
(fog or poor visibility), particles (dust), mask (poor or unhealthy air),
cracked drop (dry air or Sharav), thermometer (heat stress or danger), sun
(very high UV), and flower (pollen). The air-quality model cannot identify
smoke specifically. The wind alert uses the higher of the next-hour peak
wind and the strongest gust now or in the overlapping forecast buckets,
when it reaches 50 km/h. Other alerts
keep their generic signs. Severe cards come first in white on black, warnings
follow on dotted cards, and `+N` counts any that don't fit. The black panel
keeps the overall verdict (including the large lightning bolt for a
thunderstorm). The rest of the alert row (when the
cards leave at least 100 px) shows the first of these that has something to
say and fits, using 18 pt text where it fits and 12 pt otherwise, with bold
values. It uses the device clock, not
the cached observation time:

- The next forecast wet/dry change within 12 hourly buckets (rain observed
  now counts as wet, so it shows when the rain should stop). The rain tile
  already shows the next-hour chance.
- Up to six hourly rain chances, labeled by the start of each forecast hour,
  when at least one displayed hour reaches 20 %.
- Tomorrow's high and low after sunset; today's range is already shown
  under the current temperature.
- The next sunrise and sunset, with daylight length when both times are for
  the same day and space allows.

The row skips rain percentages when hourly data is stale or doesn't cover
the required times. Below the row comes one row of rain
chance, peak
wind and direction, current humidity, UV (visibility at night) and US AQI, reaching the bottom of
the screen; the chart and daily cards are omitted. Rain chance and peak wind
show the next-hour peak, then **Later** with the forecast for the following
hourly bucket (the one holding, or starting at, the end of the next 60
minutes) and an arrow when it rises or falls by at least 10 points or
5 km/h. Below that, rain shows the forecast amount in that bucket against the
current one (**Rain starting**, **Heavier rain**, **Steady rain**, **Lighter
rain** or **Rain ending**; nothing without measurable rain), and wind shows
the strongest gust now or in a forecast bucket overlapping the next hour. Wind
values are in km/h, named in the tile's header. The headers (**Rain**,
**Wind km/h**, **Humidity**, **UV now** or **Visibility**, **US AQI**) use the
bold 12 pt font, as do the detail lines, or 9 pt for an unusually long value. The
UV tile shows current UV first, with the remaining day's forecast peak below.
At night it shows current visibility instead (**Fog** under 1 km, **Poor**
under 2 km, **Hazy** under 5 km, **Good** under 10 km, otherwise **Clear**),
with a gauge that fills as visibility drops (0–10 km, ticks at 2 and 1 km).
The UV peak and nighttime visibility details require fresh data.
The US AQI tile shows the model's single driving pollutant when a sub-index
matches the overall AQI without a tie. For PM2.5 or PM10, it includes the
modeled concentration in µg/m³ when available; this is not a local sensor reading.
Each tile has a vertical gauge at its left edge with threshold ticks: rain 0–100%
(40, 60), wind 0–60 km/h (30, 50), humidity 0–100% (30, 60), UV 0–11 (3, 6,
8) and AQI in six equal US AQI bands. A warning triangle sits inside the
tile at its top right for rain ≥60%, wind ≥30 km/h or gusts ≥50 km/h, humidity ≤25% or dew
point ≥23 °C, UV ≥6, visibility under 2 km and AQI over 100; that tile's background is
lightly dotted. A severe level turns the tile white on black, with the
octagon sign instead: a downpour
(≥8 mm in an overlapping forecast bucket) or a storm verdict, gusts or peak
wind ≥50 km/h, heat stress (wet bulb ≥26 °C) on the humidity tile, UV ≥8,
visibility under 1 km and
AQI over 150. **Feels** appears only if it differs from the current air
temperature by at least 2 °C. It's shown once: in the verdict chip if the
current feels-like reading supports a hot or cold verdict, otherwise under
the main temperature. The panel doesn't repeat rain, wind or nighttime
visibility from the tiles, but can show low daytime visibility for
**Use caution**. The reason line in the panel is a short phrase such as
"Likely within the hour" or "Weather looks good". The **Go** verdict is about
weather only: it can say "Weather OK; poor air" or "Weather OK; unhealthy air"
when the modeled AQI is elevated. When
sunrise or sunset is under an hour away, its icon and a bar above the
temperature count down to it, without text: the bar is full at 60 minutes and
runs from now (left) to the event, marked by a tick. Each point is dithered by
the light at that time on a one-hour ramp: black an hour before sunrise to
white at sunrise, and white an hour before sunset to black at sunset. It is
drawn without a background.

### Orientation

The image is rotated for a device turned a quarter turn
**counter-clockwise** from portrait. If it appears upside down on your device,
build with `-DX3_ROTATE_CLOCKWISE=1` (for example by adding it to
`build_flags` in `platformio.ini`). The default orientation was confirmed on
one physical X3; the optional clockwise orientation has not been checked.

## Navigation

There are twelve dashboards in two button groups:

- **Next Page** returns to the main dashboard from any view. It does nothing
  when the main dashboard is already shown.
- **Prev Page** opens **Outside, Next Hour** from the main dashboard, then
  cycles through **Next 32 hours**, **Surf**, and back to **Outside**.
  From the other dashboards, Prev Page opens the last view in this cycle,
  or Outside if the main dashboard was last.
- **Confirm and Back** (Enter and Backspace or Escape) step through the other
  dashboards: **ATP tour** (Sport), **Trends**, **Prediction Markets**,
  **Markets**, **Tech & AI**, **WSL Tour**, **X3's Diary** and **Then & Here**,
  cycling through them in that order. On Then & Here they first step through
  the day's sections.

**Next 32 hours** shows a labelled temperature curve and condition icons every
four hours; the first time label reads **Now** when the current observation
falls in the first hour. A dashed line under the curve is the feels-like
(apparent) temperature. The lowest and highest hours get black **L** and **H**
tags, and time labels within two hours of them are left out. A pale stipple shades
sunset to sunrise behind the curve, fading in and out through twilight (until
the sun is 18° below the horizon), and a dashed divider marks each local midnight
on both plots. In the lower plot, pale bars use the left rain-chance scale
(%), and a dotted line shows relative humidity on the same 0-100 scale, labelled
only when it needs attention: the muggiest hour when its dew point reaches
20 °C, and the driest hour at 30% or below. The heaviest hour of
rain is tagged with its rate and the 32-hour total when it reaches 1 mm; a
dry day (every rain chance below 20% and under 0.1 mm in total) shows a
**No rain in 32 h** pill instead. The black line is wind speed, and hourly
capped marks show gusts on the same right-hand scale (km/h). Only the highest
gust is labelled. A dash marks missing rain data, and missing wind breaks the
line.

With no alerts the title reads **NEXT 32 HOURS - TEMPERATURE**, followed on
the right by a summary such as `Dry, low 6° 07:00, high 21° 14:00` (or
`Rain up to N%, ...`). Otherwise alert pills in the Weather dashboard's style
follow the title, severe ones first (black with a white icon), then warnings
(dotted with a double outline), with `+N` when they don't all fit:
storms (or **Storm risk** at CAPE 1000 J/kg or more), strong gusts (50 km/h or
more), downpours (8 mm/h or more), heavy rain (20 mm in total, severe from
50 mm), rain chance of 40% or more, air quality (US AQI over 100, severe over
150), dust (from 50 µg/m³, severe from 200) and UV (6 or more, severe from 8).
Each alert also gets a small round marker with its icon at its hour on the
chart. Windows span consecutive qualifying hours; gaps in time or data split
them, and a single qualifying reading shows its time. These are forecast
indicators, not official warnings. Stale hourly data stays visible with a
**STALE** label in place of the alerts and summary.

From a weather view, Confirm or Back resumes the last secondary dashboard
without stepping. All dashboards share the top bar
(date and time, battery, network status, calendar text and moon); only the
title at the left differs: the location on the three weather views (the 24-hour
view names itself above its chart), "ATP TOUR" on Sport and "SURF - HILTON"
on Surf, "TRENDS" on Trends, "PREDICTION MARKETS", "MARKETS" or "TECH & AI". To add or remove a dashboard, edit the
navigation in `src\navigation.h` and the view table in `src\views.cpp`.

Press **Power** to wake the sleeping device for navigation (in the emulator,
press `P`). The other buttons cannot wake it from deep sleep. After 30 seconds
without input, it returns to sleep until the next scheduled refresh.
Release Power so the device can return to sleep. The screen remains visible
during sleep.

The displayed current, daily and hourly weather are retained across deep sleep
in a bounded, checksummed RTC-memory snapshot, and the ATP, surf, trends, prediction,
markets, tech and WSL digests in separate ones. The weather snapshot stores forecast numbers as
whole multiples of their source precision and packs the calendar text, so the
restored values are the fetched ones. Power-on and every restart (reset, crash, brown-out)
fetch all dashboards. A timed wake refreshes the weather and fetches the other
digests when due. A Power wake shows the retained data and, by default, leaves updates to
the timer; without usable cached weather it fetches every dashboard. Build
with `refresh_on_power` set to `true` in `wake_schedule.json` to refresh every dashboard on each Power wake,
even during a paused period, redrawing once when done. Timer and
Power wakes return to the dashboard last shown (kept in a small checksummed RTC
snapshot); power-on and restarts start on the main dashboard. Screen updates use
full e-ink refreshes, while button actions are collected in the background.
A failed panel update is retried after a delay; only a completed update changes
the saved last-shown view. Empty digest views keep their latest
fetch error across sleep.
A button press counts only after the buttons have read as released for 35 ms,
so a reading that looks pressed from the moment of a wake cannot switch the view.
Each accepted button action is logged on the serial port.
Button ADC thresholds and Power wake still need validation on physical hardware.

## Sport dashboard (ATP tour)

The Sport dashboard is designed to be read at a glance:

- **Left — Match to Watch:** the strongest model-backed upset threat in the
  next 24 hours against a top-50 opponent. The big percentage is the
  lower-ranked player's chance to win this match, not the title. The tile
  gives the matchup, time, head-to-head from tracked matches when known, and
  any large edge over the rankings-only estimate. Material heat or rain is
  shown when space permits. Without a qualified matchup, it gives event context,
  not a live score or a placeholder pairing.
- **Center — Title Outlook:** the top three title chances, the current
  leader's change since the previous digest day and the biggest move among
  tracked contenders. A newly confirmed draw or the mover's elimination is
  labeled without attributing the entire move to either. Otherwise the
  tile shows the projected-draw status or the next opponent. From the
  quarter-finals the bracket can show match chances when there is no bigger
  title story; after the final the tile shows how the original pick did.
  A Slam or the ATP Finals within
  45 days takes precedence over the current or next tournament.
- **Right — Hidden Story:** the Finals qualification cut when relevant,
  then confirmed field changes, points to defend, qualifier runs, upsets,
  surface records and unusual recent performances. The first qualifying
  story wins; a lower-priority one does not rotate into its place. Quiet
  days show the next Slam or other season context, not a top-four ladder.
- **Season strip:** the year's surfaces with the Grand Slams and the ATP
  Finals marked above, a marker at today and each finished one's winner
  ("SIN", "ALC") under it.
- **Heading and footer:** the heading signals what to look for rather than
  repeating the latest news headline. The footer identifies model or
  head-to-head context, and shows when the digest was updated.

All text is at least 12 pt (FreeSans 12 pt, bold 12, 18 and 24 pt, and the
60 px numbers); the device wraps or shortens text that does not fit.

PICK estimates are model probabilities, not betting odds. The digest updates
overall and surface Elo from the last two years of completed ATP singles
results (excluding retirements and walkovers). It blends the two ratings
70/30, falls back to ranking points for players without results, and adjusts
men's Grand Slam matches for best-of-five. Before the draw, a Slam projection
fills open slots by ATP rank, excluding edition-specific absences confirmed by
the organiser, and protects the top 32 seeds. Once ESPN has named the field and
current-round pairs, simulations honour those matches and completed results;
future pairings are approximated. The ATP Finals still use simulated groups
until the knockout lineup is available. Injuries and withdrawals aren't
automatically tracked before the draw, so the projected field can change.

The data comes from a small digest, `tennis.json` (about 1 KB), that
`tools\tennis_digest.py` builds from ESPN's public ATP endpoints (rankings and
a 70-day scoreboard window). If the site rankings are unavailable,
the digest uses ESPN Core's latest published snapshot. ESPN's APIs are
undocumented and may change. The workflow `.github\workflows\tennis-digest.yml`
publishes it hourly to GitHub Pages at
`https://guyker.github.io/xteink-x3-dashboard/tennis.json`;
the repository owner must set **Settings > Pages > Source** to **GitHub
Actions** once. GitHub disables scheduled workflows after 60 days without
repository activity. The optional repository variable `TENNIS_FAVOURITES`
(last names, comma separated) breaks ties between
equally strong matchup stories. Build with
`-DX3_SPORT_URL=\"...\"` to use another location. To try the digest
locally, run `python tools\tennis_digest.py --output .cache\tennis.json`; add
`--now 2026-01-21T03:00Z` to replay a past tournament week with dated ESPN
rankings. The trend, champion verdict and season's winners use the previous
run's result:
`--state <file>` reads and rewrites it, and the workflow publishes it next to
the digest as `state.json` and fetches it on the next run. Without it the
digest still works, with no trend and only the winners it can look up.

The state also holds match history: the digest reads past ESPN scoreboards
in 60-day pieces on the first run (or when upgrading older state), then
adds each run's results. The Elo match log keeps only the last two years.
The head-to-head, win streaks, surface records
and the Race come from it, so they count only matches since that date. The
Race to the Finals is estimated from the round reached and each category's
points (unknown events count as ATP 250; team events are left out), because
ESPN publishes no Race ranking. Wild cards cannot be told apart. The venue's
weather is looked up once per place with Open-Meteo's geocoding and fetched
from its forecast on each run; when Open-Meteo refuses a run (it rate-limits GitHub's shared runners), the last forecast, up to a day old, is used.

The device fetches the digest on the weather's timed wakes: on the wake that
brings its age closest to one hour (every fourth wake at 15-minute intervals,
every third at 20, every second at 30, and every wake when slower than
hourly), so it adds no wakes of its own. A failed fetch keeps the previous
digest, is retried on the next wake and does not affect the weather's retry
ladder. The footer shows "Updated 14:02" after the note, or "OLD DATA" with the
date once it is more than three hours old. The displayed time is the digest's
own `generated` time, or `--:--` if missing; freshness still uses the earlier
of generation and device fetch time. Before the first fetch the
dashboard says the news is not loaded yet.

## Surf dashboard (Tel Aviv / Hilton)

- **Headline:** a short forecast for the current hour, for example
  `0.6 m waves, 12 km/h offshore`. The right side separately shows the
  current hour's primary swell height and period when available, for example
  `Primary swell 0.4 m / 8 s`. Both heights are modeled offshore. Wind is
  sustained and described relative to Hilton's west-facing beach. Missing
  readings are omitted. This is not a live observation or a surf rating.
- **24-hour rail:** the modeled significant offshore wave height at Hilton
  for the next 24 hours, starting at the current hour (marked under the
  chart). Readings every three hours show Israel time, primary swell period in
  seconds, and wind speed. Both rows use north-up arrows that point where
  the swell or wind is going (e.g. a swell from the west points right).
  The wave height is an offshore model value, not
  the breaking-wave height at the beach.
- **Gusts:** wind icons at the top edge of the chart show peak gust speeds
  (km/h) at the three-hour time marks where gusts are at least 10 km/h above
  sustained wind. The wind row below shows only sustained wind.
- **Cloud cover:** a 0–100% curve shares the wave chart across all 24 hours,
  including overnight, with a uniform light texture beneath it. The icon on
  the left summarizes the current forecast hour: clear below 15% total cover, otherwise
  the dominant forecast cloud layer (low, mid, or high). Layers within 10
  percentage points of the highest are shown as mixed if at least one layer
  reaches 15%. This is a layer estimate, not a cloud-family identification.
  A dashed top edge marks missing hours, and the icon says "No cloud data"
  if the current hour has no reading.
  This is a sky-cover forecast, not a prediction of shade on the beach.
- **Daylight:** a line above the plot spans sunrise to sunset. Ticks mark the
  events on the timeline, and large labels above the line show their local
  times. An endpoint outside the 24-hour window
  is not labeled. These are sunrise and sunset, not twilight or a guarantee
  of safe surfing conditions.
- **Five icon slots** (bottom left), each an icon with a label and a value:
  1. **Surface:** Clean (wind under 10 km/h and wind-waves under 20 % of the
     height), Choppy (wind from 20 km/h or wind-waves from 50 %), else
     Textured. Missing wind, or too little wave data to classify the surface,
     shows **Unknown** rather than **Clean**.
  2. **Wind vs beach:** Hilton faces west (270 degrees). Wind from within 45
     degrees of east is Offshore, of west Onshore, else Cross. Missing speed
     or direction shows **Unknown**.
  3. **Water:** sea temperature with a wetsuit hint (4/3 below 19 C, 3/2 below
     24 C, none above).
  4. and 5. **Alerts**, boxed, highest priority first: thunderstorm in the
     next 3 hours, rip risk (estimated from onshore swell size and period),
     gusts from 40 km/h, runoff after 10 mm of rain in 48 hours (the Health
     Ministry advises against swimming after rain), jellyfish season (June to
     August), dust from 50 ug/m3, UV from 8 in daylight, and estimated lifeguard
     off-duty time in daylight while the sea is rough (assumes staffing May to
     October, 07:00 to 19:00). "+N" shows the alerts that did not fit. Without
     alerts the slots show the trend over the next 6 hours (Building, Steady or Dropping, by 0.2
     m), then daylight (Daylight, Sunset within an hour, Dark), then All clear.
- **Best spots now** (bottom right): the two best-scoring of 39 known
  surf spots worldwide where it is daylight, from different regions, with
  height, swell period, wind relative to the beach and the spot's local time.
  The score adds points for size (best around 2.5 m), period, swell from the
  direction the beach faces and offshore or light wind. It is a heuristic,
  not a surf rating.

All thresholds are starting points in `tools\surf_digest.py`; tune them
against real days. Every alert is a dashboard hint, not an official warning;
jellyfish and lifeguards are seasonal rules, since no public feed was
found for them, for Israeli beach water quality or for beach flags.

The data comes from a small digest, `surf.json` (up to 2 KB), that
`tools\surf_digest.py` builds from Open-Meteo's free marine, forecast and
air-quality APIs (CC BY 4.0; about 2,000 location requests a day, within the
free non-commercial limit). The tennis workflow builds and publishes it at
the same time as `tennis.json`, since each Pages deployment replaces the
whole site. A failed build of either digest keeps its previous file and does
not stop the other. The workflow first downloads the previous site files; a
missing file (404) counts as a first run, while any other download error stops
the run so the live site and its `state.json` stay as they are. It is at
`https://guyker.github.io/xteink-x3-dashboard/surf.json`; build with
`-DX3_SURF_URL=\"...\"` to use another location. To try it locally, run
`python tools\surf_digest.py --output .cache\surf.json`.

The device fetches it on the same wakes and with the same rule as the ATP
digest, adding no wakes; a failed fetch keeps the previous digest and does not
affect the weather's retry ladder. The title line shows "Updated 19:02", or
"Old data" with the date after three hours. The displayed time is the digest's
own `generated` time, or `--:--` if missing; freshness still uses the earlier
of generation and device fetch time. The icons describe the hour after
the digest was built. Readability on the physical X3 has not been checked.

## Trends dashboard

The Trends board shows Google Trends US and Israel side by side, three searches
per country. The top search is large, with an icon row and its lead news
headline and source below it. The second and third searches sit side by side
in half-width cells below a rule (the second on the reading side: left for the
US, right for Israel), each with its kind and searches on one line and its age
on the next. Detail text uses 12 pt type and the icons are 22 px. Each icon
row shows a guessed kind
(trophy for sport, screen for TV and film, cloud for weather, bus for transit,
or nothing), a magnifier with the approximate searches, and a clock with how
long ago the trend started.

History from the previous hourly runs adds:

- **Momentum:** a black "NEW" badge for a search first seen in the region's top
  three today, or a ▲/▼ for a rank change since the previous digest, before
  the age. Ranks more than three hours old are not compared. In a half-width
  cell the age is left out when it does not fit beside the mark.
- **Volume bars:** a bar under every search count on one shared log scale
  (100 searches empty, 10 million full), so the columns can be compared.
- **Searches in both countries:** linked rings on the divider beside the row
  of a search that also appears in the other country's top three (same title,
  ignoring case, or at least two distinct shared words of four or more
  characters, ignoring common words such as "weather" or "today").
- **Topic mix:** beside each country's name, the kinds of searches seen in its
  top three over the last 24 hours, most frequent first, as icons with counts.
- **Bottom strip:** how long the current #1 has led ("#1 for 3 h, since
  22:15") and up to three earlier #1s from the last 24 hours, newest first,
  as many as fit. Times use the device's local time. When the data is old the
  first line becomes "Old data".

The Google RSS feeds have no category, so `tools\trends_digest.py` guesses the
kind from keywords in the title, news headlines and news sources (`KINDS`); a
wrong guess only changes the icon. The headline is the first related news item
with a drawable title and source; Google sometimes pairs a trend with an
unrelated article (for example, a foreign weather forecast for "weather
tomorrow" in Israel).

The hourly feed digest is built by `tools\trends_digest.py` and published as
`trends.json` by the hourly Pages workflow. It chooses the three highest-traffic
English or Hebrew Google searches from each RSS feed, dropping titles in scripts
the screen cannot draw. From Bluesky's current trends it also chooses the first
topic with status `trending`, category `science-tech`, `culture` or `other`,
and a drawable title and description. The device ignores that topic for now,
so it isn't retained. Only the first search per
country and its traffic are required, so older digests still parse; missing
searches, start times, kinds, headlines and history are simply omitted.

The digest keeps its history in `trends-state.json` next to `trends.json`
(recent ranks, earlier #1s and searches seen in the last 24 hours). The
workflow fetches the previous one from Pages and publishes the new one with
the digests; a missing or unreadable file starts the history again.

The endpoint is
`https://guyker.github.io/xteink-x3-dashboard/trends.json`. Try the digest
builder locally with `python tools\trends_digest.py --output .cache\trends.json`
(it reads and writes `.cache\trends-state.json`);
the script needs network access to Google Trends and Bluesky. A failed build
keeps the previous published digest. The device fetches Trends with the other
dashboards on weather wakes, about hourly; a failed fetch retains the last
good report and does not change the weather retry schedule. The report is
retained across deep sleep in a checksummed RTC snapshot.

## Prediction Markets dashboard

Use Confirm or Back to reach **Prediction Markets**. It lists four contracts
in two groups:

- **HOT NOW** (top, outlined topic icon): two of the hottest markets on any
  topic. Heat is 24-hour volume relative to the median of the same venue's
  candidates (Polymarket counts dollars, Kalshi contracts), weighted by the
  24-hour price move; markets in your topics get a boost (`hot_boost`). Above
  each hot row's chart, a bolt and **move** (at least `move_scale` points over
  the 24-hour window) or rising bars and **busy** (heavy trading) say why it
  was picked.
- **FOR YOU** (solid topic icon): two contracts from your topics, one per
  topic unless too few qualify. The icons are a Star of David (Israel/Middle
  East), a globe (geopolitics), a bank (Fed, rates, inflation, plus the Kalshi
  Fed decision and CPI series), a rising chart (economy and stocks) and a chip
  (AI and tech). A hot market outside them shows a flame. Polymarket events
  qualify by their tags; events also tagged crypto or sports don't.

`tools/prediction_config.json` holds the topics and their tags, the Kalshi
series, the number of FOR YOU rows, the block list and the thresholds. Every
row skips contracts ending within three days, priced below 3% or above 97%,
with no two-sided quote or a spread over 10 cents, or matching the block list.
Each event appears once, and a market closing within three days of another
venue's market on the same topic counts as the same event.

A one-winner event, such as a Fed decision, is one row: the event title, then
the leading outcome and its price in bold and the runner-up with its price
(left out below 0.5%); the outcome's name also sits above the large price.
Other rows show the question on up to two lines. Every row also shows the
venue, the time left ("in 15 days", counted in US Eastern days from the
digest's time, since venues close at the end of an Eastern day) and the Yes
bid-ask in cents, the Yes price as the midpoint of the bid and ask (not a live
quote or a calibrated probability), a narrow 24-hour chart of three-hourly
prices ending at that midpoint, on a scale of at least ten points, the 24-hour
traded amount in dollars under it (Kalshi contracts times their price), and
the move in percentage points between the samples 24 hours ago and now, bold
from 10 points; the move is left out unless both exist. Missing samples break
the line. The row with the biggest move, if at least 5 points, is drawn white
on black. A **NEW** badge under the icon marks an event first listed in the
last six hours; `prediction-state.json` keeps when each event was first and
last listed, and one missing for 48 hours counts as new again. The first run,
without that file, marks nothing.

The hourly Pages workflow publishes
[`prediction.json`](https://guyker.github.io/xteink-x3-dashboard/prediction.json)
and its state.
Run `python tools\prediction_digest.py --output .cache\prediction.json` to
generate a snapshot locally (the state goes next to it). An upstream failure keeps the previous digest; a
failed price history only drops that row's sparkline. The device fetches it
with the other digests on weather wakes, retains the last good snapshot across
sleep, and marks snapshots older than three hours as stale. It still reads the
older version 1 digest, with only titles and quotes.

## Markets dashboard

Use Confirm or Back to reach **Markets**.
It is a market brief for Israel: an edition line, a headline, four bullets and
five number tiles, each with its latest change and date and a sparkline of up
to eight observations. Stock indexes are left out: no free source allows
republishing them.

- **Tiles.** The first tiles are the `always` list in
  `tools\markets_config.json` (U.S. 10-year yield and USD/ILS). With an AI
  brief, Copilot picks the rest from the catalog for the day's story; those
  tiles carry a small **AI** mark. Without AI, or when its pick is rejected,
  the `auto` list is used (10-year, 10Y-2Y spread, USD/ILS, Brent, gold). The
  pick stays until the next brief while the values update hourly. An empty
  `always` list lets Copilot pick all five.
- **Catalog** (`ITEMS` in `tools\markets_digest.py`; `groups` in the config
  limits what Copilot may pick):

  | Group | Tile ids |
  |---|---|
  | `rates` | `us_3m`, `us_2y`, `us_10y`, `us_30y`, `spread` |
  | `central_banks` | `fed_range`, `fed_rate`, `boi_rate` |
  | `currencies` | `usd_ils`, `eur_ils`, `usd_jpy`, `usd_index` |
  | `energy` | `brent`, `wti`, `nat_gas`, `gasoline` |
  | `metals` | `gold`, `silver`, `platinum`, `copper` |
  | `crypto` | `bitcoin`, `ether`, `solana` |
  | `economy` | `cpi` (12-month change), `unemployment`, `payrolls` (monthly change), `claims`, `fed_assets` |
  | `risk` | `vix`, `breakeven`, `nfci`, `stress`, `sofr` |

- **Numbers** are fetched and formatted by `tools\markets_digest.py` every
  hour, from keyless sources: U.S. Treasury daily yields, Bank of Israel
  (representative rates and policy rate), FRED (one request per series), the
  NY Fed (Fed funds target and effective rate), gold-api.com (metals) and
  Coin Metrics community data (crypto). A source that fails keeps its last
  values; a tile older than 5 days (daily), 14 days (weekly) or 80 days
  (monthly series) says **OLD**. Metals' sparklines build one day at a time
  from the digest's own history.
- **Credits:** some FRED series are "Copyrighted: citation required": VIX © Cboe Global Markets, NFCI © Federal
  Reserve Bank of Chicago, STLFSI4 © Federal Reserve Bank of St. Louis,
  T10YIE and SOFR via FRED (Federal Reserve Bank of St. Louis and the Federal
  Reserve Bank of New York). Crypto prices: Coin Metrics Community Data,
  CC BY-NC 4.0. Remove the `risk` or `crypto` group from the config to drop
  them.
- **Text** is written by GitHub Copilot CLI in the workflow, once at the start
  of each brief window (Israel time): **Morning** 07:52 Sunday to Friday,
  **Afternoon** 16:52 and **Evening** 21:52 Monday to Friday, and **Week
  ahead** 21:52 on Saturday, about 17 calls a week (the `schedule` in
  `tools\markets_config.json`). The text stays until the
  next brief while the tiles keep updating; the header shows when it was
  written and the next brief's time. The prompt is `tools\markets_prompt.txt`.
- **Checks:** Copilot gets only the facts (no tools) and must return JSON. The
  script rejects a reply with any number that isn't in the facts, advice words
  ("buy", "sell", "should"...), text the device can't draw, or the wrong
  shape, and then writes the bullets from templates instead. A tile pick
  with an unknown, repeated or `always` id, or the wrong count, is rejected
  on its own (the `auto` tiles are used, the text is kept). Copilot never
  supplies numbers. The badge shows
  **AI** or **AUTO** accordingly. The next central-bank decision (Bank of
  Israel or Fed) comes from a fixed calendar in the script; extend it each year.

The AI calls use the built-in `GITHUB_TOKEN` with the `copilot-requests: write`
permission, so they are billed to the repository owner's Copilot plan (a brief
is estimated at under one AI credit; each call is capped at 30, the CLI's
minimum). They run in a separate `markets` job without the Pages permissions.
Set the repository variable `MARKETS_MODEL` to change the model (default
`claude-haiku-5.5`). If the job fails, the previous brief is published again.

The hourly Pages workflow publishes
[`markets.json`](https://guyker.github.io/xteink-x3-dashboard/markets.json) and
its history, `markets-state.json`. Run
`python tools\markets_digest.py --output .cache\markets\markets.json` to build
one locally with template text (add `--ai` to ask Copilot when a brief is due).
The device fetches it with the other digests, retains the last brief across
sleep, and marks numbers older than three hours as stale. This is information,
not investment advice.

## Tech & AI dashboard

Use Confirm or Back to reach **Tech & AI** (after Markets). It is a brief for a
software engineer who also invests, written
twice a day from news headlines:

- **Header:** **AI** or **AUTO**, the edition (Morning or Evening) and when it
  was written, the **Mood** (COLD, COOL, MIXED, WARM, HOT: the overall tone of
  the day's news) and the next brief's time. The mood sits on a five-segment
  COLD..HOT heat scale (blank to black): a black pointer at the current mood,
  a hollow pointer at the previous AI brief's mood, a line under the scale
  spanning the last seven AI briefs' moods, and ▲ or ▼ after the label when
  the mood changed since the previous brief.
- **Countdown:** a calendar and the nearest event within 21 days, e.g.
  "CES 6d" ("CES now" while it runs). It is on the edition line when there is
  no mood scale (AUTO, week in review), else in the footer before the update
  time. The events are dates you keep in `events` in `tools\tech_config.json`.
- **Item marks** (computed by the script): **NEW** for a story no earlier brief
  had, **DAY n** for a running one (DAY 1: already in an earlier brief today;
  matched by the words of its headlines over the last eight days), the age of
  its newest headline ("3h", "2d"; hidden when the clock is unknown or an age
  is over 30 days), and a **★** when a headline names something on your watch
  list. A story shows them in a white box on its rule, after the lens tab; the
  lead shows the star on its topic icon, the box under its coverage and the
  age under the box.
- **Lead story** across the screen: a topic icon with a lens tab and its
  coverage under it (e.g. "6 / reports"), a
  headline of up to two lines in bold 24 pt (bold 18 pt when it is longer),
  and up to three lines on why it matters to someone who builds software and
  invests.
- **Two more stories** side by side, the next most important of any topic.
  Each opens with a thick rule and a black **lens** tab: `</>` for dev (AI
  coding tools and models, developer platforms, open source, security), a
  rising chart for money (AI spending and power, chips, big tech and cloud,
  earnings, funding, IPOs, acquisitions, the economy) and a globe for world
  (world events, politics, regulation, Israel, science). Each story has a
  topic icon (AI, chip, cloud, code, deal, security, power, policy, Israel,
  world), a mark (▲ good news, ▼ setback or risk, ● neutral, ! needs attention
  now), a bold title and up to three lines of detail. A story that needs
  attention now gets a black title band with the "!" at its end. A black pill
  at the right end of the rule shows its coverage: "N reports" when several
  headlines report it, or "N HN pts" when its Hacker News story has at least
  100 points.
- **Takeaway:** one line that connects the day's stories.
- **Week in review** (Saturday, `review` in the config; no brief that day):
  up to five of the week's lead stories, one row each with its brief
  ("Mon AM"), its mood as a heat segment and the headline in bold 18 pt over
  two lines. The script picks the most reported AI leads of the last seven
  days, one per story, from the week log in `tech-state.json`; no Copilot
  call. On Sunday the Friday evening brief returns until 07:52.

Story titles are bold 18 pt and the text regular 18 pt; only the edition line
(12 pt), badges and the footer (9 pt) are smaller, and titles or a takeaway
too long for 18 pt drop to 12 pt. In AUTO briefs the lead headline is shown
in bold 24 pt (up to three lines) or bold 18 pt (up to five), and each story
is a headline of up to five lines.

- **Headlines** come from keyless feeds, fetched only when a brief is written:
  Techmeme, Hacker News (with points), the GitHub Changelog, The Verge AI,
  BBC News World and Business, and Globes (Israeli business and tech) (`feeds`
  in `tools\tech_config.json`). Each feed keeps only recent items (36 hours;
  24 for BBC, 48 for The Verge, a week for the GitHub Changelog).
- **Watch list** (`watch` in the config): names you follow, each with the
  words that count as a mention, e.g. NVIDIA: Nvidia, Jensen Huang, CUDA.
  Matching headlines are flagged to Copilot, which prefers them when they are
  about as important as others, and the item gets a ★ on the screen.
- **Text** is written by GitHub Copilot CLI at the start of each brief window
  (Israel time): **Morning** 07:52 and **Evening** 19:52, Sunday to Friday,
  12 calls a week (`schedule` in the config). The brief stays until the next
  window; in between, the workflow republishes it without fetching. The prompt
  is `tools\tech_prompt.txt`.
- **Coverage and mood trend** are computed by the script, not written by
  Copilot: Copilot lists the ids of the headlines behind each item, and the
  script counts them or reads their Hacker News points; the last seven AI
  moods are kept in `tech-state.json`.
- **Checks:** Copilot gets only the headlines (no tools) and must return JSON.
  The script rejects a reply with any number that isn't in the headlines,
  advice words ("buy", "sell", "recommend"...), unknown icons, marks, lenses,
  headline ids or mood,
  text the device can't draw, or the wrong shape. It then shows the headlines
  as published (**AUTO**): the top Techmeme or Verge headline as the lead,
  then the newest GitHub Changelog post (else the Hacker News story with the
  most points) and the top BBC World headline (else Globes, BBC Business or
  the next tech news), watch-list matches first, with icons and lenses
  guessed from the source and keywords and no mood, marks or takeaway.

The calls are billed like the Markets brief (`GITHUB_TOKEN`,
`copilot-requests: write`) and run in a separate `tech` job. Set the
repository variable `TECH_MODEL` to change the model (default
`claude-haiku-5.5`). The hourly workflow publishes
[`tech.json`](https://guyker.github.io/xteink-x3-dashboard/tech.json) and
`tech-state.json` (the current brief). Run
`python tools\tech_digest.py --output .cache\tech\tech.json` to build an AUTO
brief locally (add `--ai` to ask Copilot when a brief is due). Headlines belong
to their publishers; the dashboard shows short summaries for personal use.
This is information, not investment advice.

## WSL Tour dashboard

Press **Confirm** through Tech & AI, or **Back** three times from the ATP Tour, to
reach the men's WSL Championship Tour calendar. It is separate from the Surf
forecast. The headline and first card follow the calendar:

- **Window open:** the stop's name, the venue day out of the total, a
  progress bar, the dates and a calendar chip with the scheduled days left
  after today (or **Last day**). **Window open** means today's date is
  inside the published waiting window, not that heats have started.
- **Tour break** (between stops): days until the next window opens, a box
  per stop with the completed ones filled, and the last stop.
- **Off-season** (before the first window, or when the clock is unknown):
  **This season** with the stop and country counts, break-type counts and
  the longest gap between windows.
- **Season complete:** the final window's dates.

**Coming Up** shows the next two stops (the ones after the current stop
while a window is open) in spacious rows with dates, icons and labels for
each known primary break type: reef, point, beach, or wave pool. These
describe the venue, not the forecast or where heats will run.

The third card is the **Venue Guide** for the current or next stop: its
country, wave and a short note. A verified **Tour alert** replaces it until
the alert expires. The season timeline places each waiting window on its
actual dates: striped for closed, solid for open, and outlined for
upcoming, with a flag on the finale when finale points are published.
Dates are local to each venue. The calendar does not track calls, scores
or standings.
Edit `tools\wsl_calendar.json` when the announced schedule changes. Use the
venue's IANA time zone and inclusive `start` and `end` dates.
Set the optional `break` to `reef`, `point`, `beach`, or `pool`; omit it
when the primary break is unknown. Set the optional `country` when the
place is not the country to count (Tahiti counts as France). The optional `wave` (up to 20
characters) and `note` (up to 55) fill the Venue Guide. Add an alert to
`alerts` only for an announced change, with a `title` (20), `text` (55),
an `expires` time with its UTC offset and the announcement's `https://`
`source`; the first unexpired alert is published. Older feeds still show
names and dates.
`python tools\wsl_digest.py --output .cache\wsl\wsl.json` builds the digest
locally; the existing hourly Pages workflow publishes `wsl.json` and keeps
the previous copy if the calendar fails validation. Date changes do not
require a new firmware build. The script doesn't fetch or scrape WSL.

## X3's Diary

The Diary records battery percentage and charging, wake reasons, abnormal
restarts observed at boot, time awake, Wi-Fi connection results and signal,
feed outcomes and dashboard opens. The view mixes a short diary, an instrument
row and a 30-day battery chart; unrecorded days are gaps, not zeroes. A
rough days-left estimate appears only after several consecutive days of
measurable discharge without an intervening charge.

Nothing is uploaded. Today's working summary survives deep sleep in RTC
memory, but not power loss; a completed day is saved in the rolling NVS
history on the first later wake with a valid local date. The Diary never
schedules a wake. Open a 115200-baud serial terminal, wake the X3 with Power
and send uppercase `D` to print CSV between `Diary CSV begin` and
`Diary CSV end`. The failed-feed bitmask follows `Schedule::Feed` in order,
with Then & Here immediately after WSL. A failed Wi-Fi connection is counted
as Wi-Fi failure, not as a failed request for each feed.

Advanced gauge readings, clock-chip temperature, motion and measured energy
cost per dashboard are not in this version.

## Then & Here

**עיתון אז וכאן** (the Gazette) is laid out like a Hebrew newspaper page: a
masthead, a fixed **AND TODAY** column on the left and one historical section
on the right. The left column repeats today's forecast and sunset, the Sport
story, the Tech & AI lead and Israel's top Google search, skipping any that
have no data. The right column shows one of up to four sections, each for
this calendar date:

- **העיתון:** a curated front page from a pilot of eight Israeli newspaper
  editions. It shows the issue date, how long ago it was, a short Hebrew
  rendering of the headline (not a verbatim transcription) and a curated
  summary when available.
- **ויקיפדיה:** the highest-ranked entry from Hebrew Wikipedia's date page
  (`2 בינואר`, events, births and deaths) with its year, plus three more
  entries by year.
- **הכנסת:** a law published in the Official Gazette (ספר החוקים) on this
  date, from the Knesset's National Legislation Database, with its Knesset
  (or "ימי המנדט" for Mandate ordinances) and other laws from the same date.
- **תצלום:** a public-domain photo curated with the edition, with caption
  and credit.

The digest ranks the sections in `order`: round anniversaries (10, 25, 50,
100 years) and Israeli subjects score higher, as does a basic law. The device
splits 06:00-22:00 into equal parts, one per section in that order, so the
page changes through the day on the existing wakes (no extra wakes). Before
06:00 it shows the first section and after 22:00 the last. On the Gazette,
Confirm steps to the next section and Back to the previous one; after the
last section Confirm continues to Sport as before. The tabs along the bottom
show the day's sections, with the current one inverted. A missing source,
or a photo that hasn't downloaded, just drops its section.

Edit `tools\then_here_calendar.json` to add an edition, with its National
Library of Israel issue link and an optional `summary` of up to 210
characters in your own words. The digest prefers the same month, day and
weekday in a past year, then a Friday edition for a Saturday without a match,
then a same-date edition with a different weekday. A gap shows no newspaper
section rather than inventing a headline. The existing Pages workflow builds
`then-here.json` hourly for the current Israel date and caches successful
Wikipedia and Knesset results for the day in `then-here-state.json`. If the
live Knesset request fails, it ranks laws from the checked-in snapshot of
official publication metadata. `k_snapshot` identifies its capture date;
the workflow still retries the live source on the next run. Regenerate the
snapshot from a network that can reach the official API:

```powershell
python tools\then_here_digest.py --write-law-snapshot tools\then_here_laws.json
```

The device checks for a new day or a legacy cached edition on any existing
network refresh. It also checks for same-day updates whenever Sport is due
(hourly by default), with no extra wakes. The last successful edition is
kept in NVS when offline; unchanged content isn't written again. With the
default wake settings, pressing Power with a usable cache doesn't force a
network refresh.

To add a photo, convert it with the local Pillow tool and record its source,
license, caption and credit in the calendar entry's `photo`:

```powershell
python tools\then_here_photo.py photo.jpg tools\then_here_photos\name.bin --focus 0.5,0.4 --preview .cache\photo.png
```

The bitmap is 384 x 232, MSB-first, 1 = black. Pages publishes it in
`then-here-photos\` under its FNV-1a id. The device keeps it in RAM, caches it
in LittleFS when an already initialized `spiffs` partition is present (it
never formats the partition) and otherwise downloads it again on a later
network wake. Use only public-domain or suitably licensed photos; the pilot
photo (Menachem Begin, Tel Aviv, 25 February 1952, Hans Pinn, Government
Press Office) is in the public domain in Israel.

Wikipedia text is adapted from the Hebrew Wikipedia date article under
[CC BY-SA 4.0](https://creativecommons.org/licenses/by-sa/4.0/); the screen
credits the article and license, and the digest records the revision in
`w_rev`. Law names come from the Knesset's open data
(`KNS_IsraelLaw`, OData). To preview the data locally (`--offline` skips
Wikipedia and the Knesset):

```powershell
python tools\then_here_digest.py --date 2027-01-02 --output .cache\then-here.json
```

The Gazette's Hebrew fonts are generated by `tools\generate-hebrew-font.py`
(Pillow). Noto Sans Hebrew gives the headline (`--size 40 --name
HebrewHeadline --output src\hebrew_headline.h`), the section title (`--size 30
--weight 700 --name HebrewTitle --output src\hebrew_title.h`) and the small
text (`--size 20 --weight 500 --name HebrewSmall --output
src\hebrew_small.h`). The masthead uses Frank Ruhl Libre
(`fonts\FrankRuhlLibre-OFL.txt`): `--size 54 --weight 700 --name
HebrewMasthead --credit "Frank Ruhl Libre:FrankRuhlLibre-OFL.txt" --output
src\hebrew_masthead.h`.

### Timed wake and the X3 power latch

The firmware holds GPIO13 (`PIN_POWER_LATCH`) HIGH from the start of `setup()`
through deep sleep (`gpio_hold_en` plus `gpio_deep_sleep_hold_en`). On one X3
on battery this is what keeps the board powered while asleep:

- **Unheld:** the board apparently lost power while asleep. It didn't refresh
  on its own, and Power (or reconnecting USB) cold-booted it: reset reason 1,
  wake cause 0, RTC memory lost and the `Starting...` screen.
- **Held:** timer wakes refresh on their own, and Power wakes quickly from deep
  sleep (reset reason 8, wake cause 7) with the retained dashboards and no
  `Starting...` screen.

GPIO13 is the X4's battery latch; the pinned FreeInk profile calls it the X3's
SD-card power switch, so it probably powers both. Never drive it LOW (for
example after an SD-card session): that cuts the battery. Holding it likely
keeps the SD card powered in sleep; the X4 draws about 3–4 mA that way, and the
X3's sleep current and battery life are unmeasured. `-DX3_HOLD_POWER_LATCH=0`
removes the hold for experiments only. The boot log prints the reset reason and
wake cause (wake cause 4 is the timer, 7 is GPIO/Power, 0 is a cold boot);
see `docs/knowledge/K-001-x3-gpio13-power-latch.md`.

## Set up on a new machine

Install Git, Python 3, and
[PlatformIO Core 6.2.0 or later](https://docs.platformio.org/en/latest/core/installation/index.html),
or use the recommended pioarduino VS Code extension. The command-line examples
below use PowerShell on Windows; use the corresponding paths and shell syntax on
other systems. Installing the platform and libraries on the first build needs
internet access.

Clone the repository and switch to its root:

```powershell
git clone https://github.com/guyker/xteink-x3-dashboard.git
Set-Location xteink-x3-dashboard
```

Verify that `pio --version` works in your terminal, then build:

```powershell
pio run -e x3
```

The firmware is written to `.pio\build\x3\firmware.bin`; the same build
directory also contains the bootloader and partition table. `platformio.ini`
selects the `x3` environment, ESP32-C3 board, 16 MB DIO flash, and pioarduino
`61.04.00` (Arduino-ESP32 4.0.0, ESP-IDF 6.1.1). Adafruit GFX is pinned to
2.0.1 and pulls in Adafruit BusIO. The display driver and controller detection
are vendored from the MIT-licensed FreeInk SDK at commit
`11d2703240a5d34968e6564f95a1c372b3a7951a`, with this project's checked-refresh
and BUSY-timeout recovery retained. See `lib\FreeInk-LICENSE.txt`.

The `.pio` build directory and `emu` outputs are intentionally ignored by Git.
They must be rebuilt or recreated on the new machine. See `AGENTS.md` for a
short code map and instructions for coding agents, including the agent skills
in `.github\skills\`, the scoped instructions in `.github\instructions\` and the
knowledge notes in `docs\knowledge\`.

## Code and runtime flow

1. `setup()` initializes the display and buttons, then checks the wake cause
   (`src\wake_plan.h`). A cold start or restart fetches every dashboard; a
   timer wake fetches each when due. A Power wake shows the retained snapshot
   and fetches only without usable cached weather, unless `refresh_on_power`
   is set in `wake_schedule.json`.
2. The worker marks existing data stale, connects Wi-Fi, then fetches
   current/daily and hourly weather, then air quality (dust, US AQI, pollen),
   then, once per local date, Hebcal calendar events for three days, then the
   due digests over HTTPS. Successful results are
   published to the dashboard under a mutex.
3. The main loop processes buttons, draws the selected dashboard (main,
   Outside, 24-hour, Sport, Surf, Trends, Prediction Markets, Markets, Tech or WSL Tour) to a landscape monochrome canvas,
   rotates it to the panel's native orientation, and sends a full update to the
   e-ink panel. It sleeps
   after refresh/rendering finishes, or after an interactive session is idle.
4. Before sleep, bounded, checksummed subsets of the data are saved in RTC
   memory. A timer or Power press wakes the ESP32 and restarts `setup()`.

The wake settings are in `wake_schedule.json`. The endpoints,
Kfar Saba coordinates, pins and
rotation option are defined in `src\config.h`. The parsing,
navigation, orientation and retained-data helpers are in `src\`; `AGENTS.md`
maps them.

### Device build profiles

Stock builds (`pio run -e x3`) use the emulator's open `PICSimLabWifi` network
and never load a local profile. Build a private image without touching
hardware with `tools\x3-device.ps1 build -Source current`. `build` and `deploy`
use the separate `x3-device` PlatformIO environment, with app output in
`.pio\build\x3-device\firmware.bin` in the selected build tree.

- **Wi-Fi:** Copy `src\wifi_config.example.h` to
  `%USERPROFILE%\x3-config\wifi_config.local.h` and edit the two string literals
  locally. An explicit `-WifiConfig <file>` wins. Next is the shared file,
  then the worktree's ignored `src\wifi_config.local.h`, then the old file
  under `%USERPROFILE%\x3-backups\` (or `-BackupDir`). Without a file, private
  builds fail unless `-AllowOpenWifi` explicitly selects `PICSimLabWifi`.
- **Custom settings (optional):** Copy `device_profile.example.json` to
  `%USERPROFILE%\x3-config\device_profile.json`, or select a file with
  `-Profile <file>`. `location` uses a short ASCII display label, decimal
  latitude/longitude and an IANA zone such as `Europe/London`. Services use
  the coordinates, not the label. Use a nearby public point rather than
  home coordinates if privacy matters. `feeds` optionally overrides
  `sport`, `surf`, `trends`, `prediction`, `markets`, `tech` and `wsl` with HTTPS
  URLs without user info, queries or fragments. The default digest publishers
  still cover their original locations. `wake_schedule`, if present, is a
  complete object in the same format as `wake_schedule.json`. Older schedules
  without `dashboards.wsl` default that feed to 60 minutes.
- **Calendar:** `calendar` is `existing` or `off`. Stock location retains the
  existing Hebrew/Israeli and US events; a different location defaults to off.
  Opting in uses those same calendars, not a country-specific holiday service.
- **Time zones:** The build Python needs IANA zone data (`python -m pip install
  tzdata` on Windows if unavailable). The embedded table covers 2020 through
  2050 UTC; outside that range it uses the nearest known offset. Rebuild to
  pick up time-zone rule changes. An unset device clock still uses the
  configured unsynced sleep and retry behavior.

An invalid explicit path fails instead of falling back. Wi-Fi is compiled into
the app; generated Wi-Fi headers, images, and flash backups are private. Do
not commit or share them. Rebuild after changing inputs.

## Developer commands

`tools\x3.ps1` wraps the common commands (PowerShell 7; none of them touch a
device). Run them from the repository root, in a terminal or as VS Code tasks
(**Terminal > Run Task**, then pick an `X3:` task). Copilot Chat prompts exist
for `/build`, `/test` (runs `check`: build, then test), `/capture`,
`/compare` and `/size`; Copilot then also reads the output and images for you.

| Command | Does |
|---|---|
| `tools\x3.ps1 build` | `pio run -e x3` (finds PlatformIO's own `penv` if `pio` isn't on `PATH`). |
| `tools\x3.ps1 test` | Generates the weather catalog, runs every host C++ test and Python digest test. |
| `tools\x3.ps1` or `check` | build, then test. |
| `tools\x3.ps1 capture [views]` | Builds, runs the firmware in the emulator, navigates to each view and saves a PNG in `.cache\screens`. |
| `tools\x3.ps1 emulate` | Builds and opens the emulator window. |
| `tools\x3.ps1 compare -Baseline [views]` | Captures views (default `all`) as the "before" set in `.cache\screens\baseline`. |
| `tools\x3.ps1 compare [views]` | Captures again into `.cache\screens\current` and compares each view with the baseline. |
| `tools\x3.ps1 size [-Top N]` | Builds if needed and reports Flash, RAM and RTC memory use, the change since the last `size`, and the largest symbols. |
| `tools\x3.ps1 clean [-All]` | Removes the build (`pio run -t clean`), test binaries, emulator images and the generated weather header; `-All` also removes captures, the baseline and the last size record. |

Views are `weather` (default), `outside`, `hourly`, `sport`, `surf`,
`trends` or `all`; names follow the view table in `src\views.cpp`, so a new
dashboard is captured by its name. Options: `-NoBuild`, `-Offline` (no
network: error and stale states), `-Battery <percent>` (e.g. 15 or 5 for the
warnings) and `-Out <folder>` (capture only). For example:

```powershell
tools\x3.ps1 capture sport surf -Battery 15
```

Capture and compare need the emulator described in "Run in the X3 emulator"
(set `EINK_QEMU` to your eink-qemu checkout) and Pillow 13.0.0
(`python -m pip install Pillow==13.0.0` with Python 3.11 or later).
A capture cold-boots, so every dashboard shows live data fetched at that
moment.

### Compare screens before and after a change

```powershell
tools\x3.ps1 compare -Baseline -Offline   # before the change
# ...edit the code...
tools\x3.ps1 compare -Offline             # after; builds the new code first
```

Each view is reported as `identical`, `changed` (pixel count and the changed
area), `new` or `missing`. For each changed view,
`.cache\screens\diff\<view>.png` shows before | after | the changed pixels in
red. Use `-Offline` on both runs for a refactor: offline screens are identical
on every run, so any difference comes from the code. Live captures also differ
when the time, weather or digests change. The baseline is kept until the next
`compare -Baseline` or `clean -All`; `compare -Baseline <views>` replaces only
those views. An offline run takes about 2 minutes per view, because each Power
wake waits out the 30-second Wi-Fi timeout.

### Size

`tools\x3.ps1 size` prints Flash (2 MB app slot), RAM and RTC memory (8 KB,
which holds every retained snapshot) with the change since the previous
`size` run, then the largest symbols in each (`-Top 20` for more). Check RTC
memory whenever a retained snapshot grows: every snapshot must fit in it
together.

## Run host tests

The standalone tests do not require a device, Arduino, or PlatformIO. Install a
host C++ compiler such as MinGW-w64 and ensure `g++` is on `PATH`. In PowerShell:

```powershell
python tools\weather_codes.py
if ($LASTEXITCODE -ne 0) { throw "Weather catalog generation failed" }
python tools\wake_schedule.py
if ($LASTEXITCODE -ne 0) { throw "Wake schedule generation failed" }
New-Item -ItemType Directory -Force .cache\host-tests | Out-Null
Get-ChildItem tests\*_test.cpp | ForEach-Object {
  $exe = Join-Path .cache\host-tests ($_.BaseName + '.exe')
  & g++ -std=c++17 -Wall -Wextra $_.FullName -o $exe
  if ($LASTEXITCODE -ne 0) { throw "Compile failed: $($_.Name)" }
  & $exe
  if ($LASTEXITCODE -ne 0) { throw "Test failed: $($_.Name)" }
  Write-Host "PASS $($_.Name)"
}
```

These tests cover helper logic, not the hardware, network, display, or full
firmware integration. The digests' rules have Python tests (standard library
only, network mocked):

```powershell
Get-ChildItem tests\*_test.py | ForEach-Object {
  python $_.FullName
  if ($LASTEXITCODE -ne 0) { throw "Test failed: $($_.Name)" }
}
```

This runs the digest suites (`tests\*_digest_test.py`) and
`tests\wake_schedule_test.py` for the schedule generator.

Edit `weather_code_descriptions.json` to change a weather code's description
or meaning. PlatformIO generates the firmware lookup from it automatically;
the Surf digest reads the same JSON directly to identify thunderstorms and
distinguish heavy storms and hail in the next three hours.

## Run in the X3 emulator

The current firmware boots, fetches, navigates and draws every dashboard in
the emulator. That does not validate the real panel, button thresholds,
timing, power or battery life.

Use [eink-qemu 0.12.2](https://github.com/serialx/eink-qemu/releases/tag/0.12.2).
Obtain its `riscv32-softmmu` Windows build or build it using the upstream
instructions, and use `mkflash.py` from the same release. If the Windows
archive reports `Failed loading SDL3 library`, place `SDL3.dll` from the
[official SDL3 x64 runtime](https://github.com/libsdl-org/SDL/releases/tag/release-3.4.22)
beside `qemu-system-riscv32.exe`. The commands may require adjustment for
other releases.

Set the `EINK_QEMU` environment variable to your eink-qemu checkout (its QEMU
binary under `build\qemu\bin`, `build` or `bin`; `mkflash.py` under
`eink-qemu`). Then `tools\x3.ps1 emulate` opens the window and
`tools\x3.ps1 capture` saves screenshots (see "Developer commands"). Both use
`tools\emulator.py`, which writes its flash image and serial log to
`.cache\emu`.

To run it by hand instead, set `$EinkQemu` to the same checkout and run from
this project's root after building:

```powershell
$EinkQemu = "<path-to-eink-qemu>"
New-Item -ItemType Directory -Force emu
python "$EinkQemu\eink-qemu\mkflash.py" .pio\build\x3 emu\hello-x3.bin
Copy-Item emu\hello-x3.bin emu\hello-x3.bin.run -Force

& "$EinkQemu\build\qemu\bin\qemu-system-riscv32.exe" `
  -global driver=timer.esp.timg,property=wdt_disable,value=true `
  -machine x3 `
  -drive file=emu\hello-x3.bin.run,if=mtd,format=raw `
  -serial null `
  -chardev stdio,id=cdc `
  -global driver=misc.esp32s3.usb_serial_jtag,property=chardev,value=cdc `
  -monitor none -display sdl `
  -icount shift=0,sleep=on `
  -nic user,model=esp32_wifi
```

The `.run` copy keeps QEMU's flash writes separate from the packaged image.
The timer watchdog is disabled **only in QEMU** because this emulator keeps
the CPU running during timed deep sleep, otherwise causing a watchdog reset.
This workaround can hide genuine watchdog faults in the emulator; the firmware
does not disable the hardware watchdog. Emulated sleep does not measure battery
usage and may still consume host CPU.
The emulated BQ27220 reports 80% by default. Add
`-global bq27220.soc=15` (low) or `-global bq27220.soc=5` (critical) to see the
battery warnings, or
`-global bq27220.current-ma=300` to see the charging bolt.
Without a local Wi-Fi configuration, the firmware uses the emulator's open
`PICSimLabWifi` network.

## Physical X3: preparation and first test

The landscape dashboard and default orientation were observed on one physical
X3 using the UC8279 controller. Other devices, buttons, wake behavior, and
battery life remain unverified. A wrong image, partition table, or boot
setting can make the device unusable until recovered. Keep it charged and do
not erase flash or change security/eFuse settings as a troubleshooting shortcut.

1. Obtain the X3's data-capable magnetic USB cable, turn the device on, and
   connect it. Identify its actual COM port in Windows Device Manager. If no
   port appears, resolve the connection before proceeding.
2. Before writing anything, make and safely store a **full flash backup**.
   The community [X3 flashing guide](https://github.com/zocs/eink-quick-flasher/blob/main/X3-FLASHER-GUIDE-EN.md)
   describes a 16 MB backup and restore procedure. Verify the chip and flash
   size, check the backup completed successfully, and understand the restore
   procedure and any flash-encryption limitations for your device. Keep the
   backup outside the repository; it may contain private configuration.
3. Configure Wi-Fi using the shared local file described in Device build
   profiles. Do not commit or share credentials.
4. After building and confirming the backup and recovery plan, inspect the
   build's upload configuration and the device's existing partition layout.
   The build uses `partitions.csv` with two 2 MB application slots; a stock
   or other OTA layout may differ. The successful test device already had
   that layout, and only its application at `0x10000` was updated. Check the
   actual binary length against the selected application slot. Don't assume
   that writing only `firmware.bin` is sufficient on another device or layout.
   If the upload method or recovery path is unclear, stop before flashing.

   **The following command writes device flash.** PlatformIO's upload target
   can write multiple flash regions; it was not used for the successful
   application-only update. Do not run it unless its effects are appropriate
   for the device and recovery plan. Replace `COM4` with the detected port:

   ```powershell
   pio run -e x3 -t upload --upload-port COM4
   ```

   Check its output for errors.
5. Observe serial output at 115200 baud, for example
   `pio device monitor --port COM4 --baud 115200`. Check network connection,
   refresh completion, screen orientation, the displayed data, all navigation buttons,
   timed wake, and Power wake. Disconnect USB to assess battery use; neither
   emulator behavior nor a short USB-powered test establishes battery life.

The button ADC thresholds, wake behavior, battery life, and behavior on other
panel variants still need real-device confirmation. A successful build or
emulator run does not validate them.

### Device script

`tools\x3-device.ps1` wraps steps 2-5 with checks (PowerShell 5.1 or 7; the
VS Code `X3 device:` tasks run it with the built-in Windows PowerShell, so
they don't need PowerShell 7, and the Copilot `/deploy` prompt uses it too):

| Command | Does |
|---|---|
| `ports` | Lists serial ports and marks the X3 (Espressif USB). |
| `info` | Chip, MAC, flash size, partition table against `partitions.csv`, the active app slot, backups and the last deploy. |
| `backup -Full` | Reads and verifies the whole 16 MB (the golden backup, needed once per device). |
| `backup` / `backups` / `verify <file>` | App-slot backup; list and re-hash backups; compare a file with the flash. |
| `deploy [-Source main\|current]` | Builds and tests `origin/main` (clean, in `.cache\deploy\main`) or this checkout, then flashes it. |
| `build [-Source main\|current]` | Builds and tests the device image with the same profile lookup, without accessing hardware. |
| `flash [-Image file]` | Flashes an existing build. |
| `restore <file>` | Writes a backup back (an app backup or the full one). |
| `log [-Seconds N]` / `monitor` | Saves and summarizes the serial output; interactive monitor. |

Before writing, `flash` and `deploy` check the image (size, ESP32-C3 app),
the chip (16 MB), the golden backup's hash, the partition table and that
otadata boots `ota_0`, then back up the current app and ask you to type
`FLASH` (`restore` asks for `RESTORE`). They write only the app at
`0x10000`, verify it, restart the X3, append to `deploy-log.jsonl` and
capture the boot log. A sleeping X3 has no USB port, and a Power press keeps
it on USB for only about 30 s: press Power while the script waits for it
(`deploy` connects before it builds, then holds the X3 in its bootloader), or
pass a long `-WaitSeconds` to catch the next timed wake. Backups and the log live in
`%USERPROFILE%\x3-backups\<mac>\`. Keep shared build inputs separately in
`%USERPROFILE%\x3-config\`.

## Notes

- Weather, air quality (Open-Meteo) and Hebcal are fetched over HTTPS,
  verified against the ESP-IDF certificate bundle; certificate dates are not
  checked, so the device does not need a valid clock. Forecasts may be
  delayed or unavailable.
- The emulator's panel console is portrait (528×792); `tools\emulator.py`
  rotates captures to the landscape layout (`--clockwise` matches
  `X3_ROTATE_CLOCKWISE=1`).
- Build output, emulator images and captures (`.cache\`) are ignored by Git.

The temperature digits are generated from Inter Bold. Its license is included
in `fonts\Inter-OFL.txt`. To regenerate `src\large_digits.h`, install Pillow 13.0.0
and run `python tools\generate-large-digits.py <path-to-Inter.ttf>`. The
Sport dashboard's 60 px numbers, `src\sport_digits.h` (about 3 KB), come from
the same script; its docstring gives the command.

Hebrew event names use `src\hebrew_font.h`, generated from Noto Sans Hebrew
(`fonts\NotoSansHebrew-OFL.txt`) with
`python tools\generate-hebrew-font.py <path-to-NotoSansHebrew.ttf>`. The
font holds only the Hebrew letters (at codes 0x80 to 0x9C, see
`src\hebrew_text.h`), geresh, gershayim, digits and a little punctuation, about
2 KB. Text is reordered for right-to-left display on the device; vowel points
are dropped. Event icons in `src\event_icons.h` (about 11 KB) are generated
from monochrome Noto Emoji (`fonts\NotoEmoji-OFL.txt`) with
`python tools\generate-event-icons.py <path-to-NotoEmoji.ttf>`; the flags and
the matzah are drawn in code.

Jewish calendar data comes from [Hebcal.com](https://www.hebcal.com), licensed
under the Creative Commons Attribution 4.0 International License.
