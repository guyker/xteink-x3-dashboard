#include <cassert>
#include "../src/navigation.h"

using namespace Navigation;

int main() {
  View v = View::Dashboard;
  assert(!apply(v, Action::None) && v == View::Dashboard);
  assert(!apply(v, Action::Back) && v == View::Dashboard);
  assert(apply(v, Action::Confirm) && v == View::Hourly);
  assert(!apply(v, Action::Confirm) && v == View::Hourly);
  assert(apply(v, Action::Back) && v == View::Dashboard);
  assert(apply(v, Action::Next) && v == View::Hourly);
  assert(apply(v, Action::Previous) && v == View::Dashboard);
  assert(apply(v, Action::Previous) && v == View::Hourly);
  assert(apply(v, Action::Next) && v == View::Dashboard);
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
