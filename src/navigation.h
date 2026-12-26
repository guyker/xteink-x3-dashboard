#pragma once
#include <stddef.h>
#include <stdint.h>

namespace Navigation {
enum class Action : uint8_t { None, Previous, Next, Confirm, Back };
enum class View : uint8_t { Dashboard, Hourly, Sport, Surf };

// Two button groups: Previous/Next step through the weather views, Back and
// Confirm through the other dashboards. Pressing a group's button while
// another group is shown returns to the view last shown in that group. To add
// or remove a dashboard, edit View and these lists.
constexpr View WEATHER_VIEWS[] = {View::Dashboard, View::Hourly};
constexpr View OTHER_VIEWS[] = {View::Sport, View::Surf};
constexpr uint8_t WEATHER_COUNT = sizeof(WEATHER_VIEWS) / sizeof(WEATHER_VIEWS[0]);
constexpr uint8_t OTHER_COUNT = sizeof(OTHER_VIEWS) / sizeof(OTHER_VIEWS[0]);

struct State {
  View view = WEATHER_VIEWS[0];
  uint8_t weather = 0, other = 0;  // Last shown index in each group.
};

inline bool inWeather(View view) {
  for (View v : WEATHER_VIEWS)
    if (v == view) return true;
  return false;
}

inline uint8_t step(uint8_t index, uint8_t count, bool forward) {
  return forward ? (index + 1) % count : (index + count - 1) % count;
}

inline bool apply(State &state, Action action) {
  if (action == Action::None) return false;
  const bool weatherKey = action == Action::Previous || action == Action::Next;
  const bool forward = action == Action::Next || action == Action::Confirm;
  const bool here = weatherKey == inWeather(state.view);
  View next;
  if (weatherKey) {
    if (here) state.weather = step(state.weather, WEATHER_COUNT, forward);
    next = WEATHER_VIEWS[state.weather];
  } else {
    if (here) state.other = step(state.other, OTHER_COUNT, forward);
    next = OTHER_VIEWS[state.other];
  }
  if (next == state.view) return false;
  state.view = next;
  return true;
}

inline Action decodePrimary(int value) {
  if (value < 500) return Action::Next;
  if (value >= 1000 && value <= 1950) return Action::Previous;
  if (value >= 2300 && value <= 3100) return Action::Confirm;
  if (value >= 3200 && value <= 3850) return Action::Back;
  return Action::None;
}

inline Action decodeSecondary(int value) {
  if (value < 500) return Action::Next;
  if (value >= 1700 && value <= 2750) return Action::Previous;
  return Action::None;
}

class Debouncer {
 public:
  Action update(Action raw, uint32_t now) {
    if (raw != candidate_) {
      candidate_ = raw;
      changedAt_ = now;
    }
    if (candidate_ != stable_ && now - changedAt_ >= 35) {
      stable_ = candidate_;
      if (stable_ == Action::None) armed_ = true;
      else if (armed_) {
        armed_ = false;
        return stable_;
      }
    }
    return Action::None;
  }

 private:
  Action candidate_ = Action::None;
  Action stable_ = Action::None;
  uint32_t changedAt_ = 0;
  bool armed_ = true;
};
}
