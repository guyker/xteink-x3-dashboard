#pragma once
#include <stdint.h>

namespace Navigation {
enum class Action : uint8_t { None, Previous, Next, Confirm, Back };
enum class Widget : uint8_t { Weather, News, Stocks };

struct State {
  Widget selected = Widget::Weather;
  bool selectionVisible = false;
  bool detail = false;
};

inline bool apply(State &state, Action action) {
  if (action == Action::None) return false;
  if (state.detail) {
    if (action == Action::Back) {
      state.detail = false;
      state.selectionVisible = true;
      return true;
    }
    return false;
  }
  if (action == Action::Back) {
    if (!state.selectionVisible) return false;
    state.selectionVisible = false;
    return true;
  }
  if (!state.selectionVisible) {
    state.selectionVisible = true;
    return true;
  }
  if (action == Action::Confirm) {
    state.detail = true;
    return true;
  }
  int index = static_cast<int>(state.selected);
  index = (index + (action == Action::Next ? 1 : 2)) % 3;
  state.selected = static_cast<Widget>(index);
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
