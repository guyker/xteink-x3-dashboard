#include <cassert>
#include "../src/navigation.h"

using namespace Navigation;

int main() {
  State s;
  assert(!s.selectionVisible && s.selected == Widget::Weather);
  assert(apply(s, Action::Previous));
  assert(s.selectionVisible && s.selected == Widget::Weather);
  assert(apply(s, Action::Previous) && s.selected == Widget::Stocks);
  assert(apply(s, Action::Next) && s.selected == Widget::Weather);
  assert(apply(s, Action::Next) && s.selected == Widget::News);
  assert(apply(s, Action::Back) && !s.selectionVisible);
  assert(!apply(s, Action::Back));
  assert(apply(s, Action::Confirm) && !s.detail && s.selected == Widget::News);
  assert(apply(s, Action::Confirm) && s.detail);
  assert(!apply(s, Action::Previous) && s.detail);
  assert(!apply(s, Action::Next) && s.detail);
  assert(!apply(s, Action::Confirm) && s.detail);
  assert(apply(s, Action::Back) && !s.detail && s.selectionVisible);
  assert(apply(s, Action::Confirm) && s.detail);
  assert(decodePrimary(3597) == Action::Back);
  assert(decodePrimary(2694) == Action::Confirm);
  assert(decodePrimary(1493) == Action::Previous);
  assert(decodePrimary(5) == Action::Next);
  assert(decodePrimary(4095) == Action::None);
  assert(decodeSecondary(2242) == Action::Previous);
  assert(decodeSecondary(5) == Action::Next);
  assert(decodeSecondary(4095) == Action::None);
  Debouncer d;
  assert(d.update(Action::Next, 1) == Action::None);
  assert(d.update(Action::Next, 36) == Action::Next);
  assert(d.update(Action::Next, 500) == Action::None);
  assert(d.update(Action::None, 501) == Action::None);
  assert(d.update(Action::None, 536) == Action::None);
  assert(d.update(Action::Next, 537) == Action::None);
  assert(d.update(Action::Next, 572) == Action::Next);
}
