#pragma once
#include <stddef.h>
#include <stdint.h>

namespace Navigation {
enum class Action : uint8_t { None, Previous, Next, Confirm, Back };
enum class View : uint8_t {
  Dashboard, Hourly, Sport, Surf, Outside, Trends, Prediction, Markets, Tech, Wsl,
  Diary, ThenHere, Count
};

constexpr View OTHER_VIEWS[] = {View::Sport, View::Trends, View::Prediction, View::Markets,
                                View::Tech, View::Wsl, View::Diary, View::ThenHere};
constexpr uint8_t OTHER_COUNT = sizeof(OTHER_VIEWS) / sizeof(OTHER_VIEWS[0]);

constexpr uint8_t MAX_PAGES = 8;

struct State {
  View view = View::Dashboard;
  View weather = View::Dashboard;
  uint8_t other = 0;
  uint8_t page = 0;  // Section offset within a paged view (the Gazette).
};

inline bool inWeather(View view) {
  return view == View::Dashboard || view == View::Outside || view == View::Hourly ||
         view == View::Surf;
}

// Whether a state restored from memory can be shown and navigated safely.
inline bool valid(const State &state) {
  return static_cast<uint8_t>(state.view) < static_cast<uint8_t>(View::Count) &&
         inWeather(state.weather) && state.other < OTHER_COUNT && state.page < MAX_PAGES;
}

inline uint8_t step(uint8_t index, uint8_t count, bool forward) {
  return forward ? (index + 1) % count : (index + count - 1) % count;
}

// pages: how many sections the current view can step through (the Gazette's
// available sections). Confirm and Back move between them before leaving the view;
// any view change starts the next view at its first page.
inline bool apply(State &state, Action action, uint8_t pages = 1) {
  if (action == Action::None) return false;
  if (state.view == View::ThenHere) {
    if (action == Action::Confirm && state.page + 1 < pages) {
      state.page++;
      return true;
    }
    if (action == Action::Back && state.page > 0 && state.page < pages) {
      state.page--;
      return true;
    }
  }
  View next;
  if (action == Action::Next) {
    next = state.weather = View::Dashboard;
  } else if (action == Action::Previous) {
    // Resume the last view in this group when returning from another dashboard.
    if (inWeather(state.view) || state.weather == View::Dashboard) {
      switch (state.view) {
        case View::Outside: state.weather = View::Hourly; break;
        case View::Hourly: state.weather = View::Surf; break;
        default: state.weather = View::Outside; break;
      }
    }
    next = state.weather;
  } else {
    if (!inWeather(state.view))
      state.other = step(state.other, OTHER_COUNT, action == Action::Confirm);
    next = OTHER_VIEWS[state.other];
  }
  if (next == state.view) return false;
  state.view = next;
  state.page = 0;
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

// A press counts only after the button has been seen released for 35 ms, so a
// reading that looks pressed from wake (settling ADC, held button) is ignored.
class Debouncer {
 public:
  Action update(Action raw, uint32_t now) {
    if (!started_ || raw != candidate_) {
      started_ = true;
      candidate_ = raw;
      changedAt_ = now;
    }
    if (now - changedAt_ < 35) return Action::None;
    if (candidate_ == Action::None) {
      stable_ = Action::None;
      armed_ = true;
    } else if (candidate_ != stable_) {
      stable_ = candidate_;
      if (armed_) {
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
  bool started_ = false;
  bool armed_ = false;
};
}
