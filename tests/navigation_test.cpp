#include <cassert>
#include "../src/navigation.h"

using namespace Navigation;

int main() {
  State s;
  assert(s.view == View::Dashboard);
  assert(!apply(s, Action::None) && s.view == View::Dashboard);
  // Next returns home; Previous skips home when cycling secondary views.
  assert(!apply(s, Action::Next) && s.view == View::Dashboard);
  assert(apply(s, Action::Previous) && s.view == View::Outside);
  assert(apply(s, Action::Previous) && s.view == View::Hourly);
  assert(apply(s, Action::Previous) && s.view == View::Surf);
  assert(apply(s, Action::Previous) && s.view == View::Outside);
  assert(apply(s, Action::Next) && s.view == View::Dashboard);
  assert(apply(s, Action::Previous) && s.view == View::Outside);
  assert(apply(s, Action::Previous) && s.view == View::Hourly);
  assert(apply(s, Action::Previous) && s.view == View::Surf);
  // OK and Back step through the secondary dashboards.
  assert(apply(s, Action::Confirm) && s.view == View::Sport);
  assert(apply(s, Action::Confirm) && s.view == View::Trends);
  assert(apply(s, Action::Back) && s.view == View::Sport);
  assert(apply(s, Action::Confirm) && s.view == View::Trends);
  assert(apply(s, Action::Confirm) && s.view == View::Prediction);
  assert(apply(s, Action::Confirm) && s.view == View::Markets);
  assert(apply(s, Action::Confirm) && s.view == View::Tech);
  assert(apply(s, Action::Confirm) && s.view == View::Wsl);
  assert(apply(s, Action::Confirm) && s.view == View::Diary);
  assert(apply(s, Action::Confirm) && s.view == View::ThenHere);
  assert(apply(s, Action::Confirm) && s.view == View::Sport);
  assert(apply(s, Action::Back) && s.view == View::ThenHere);
  assert(apply(s, Action::Back) && s.view == View::Diary);
  assert(apply(s, Action::Back) && s.view == View::Wsl);
  assert(apply(s, Action::Back) && s.view == View::Tech);
  assert(apply(s, Action::Back) && s.view == View::Markets);
  assert(apply(s, Action::Back) && s.view == View::Prediction);
  // Previous resumes the last secondary weather view; OK/Back still resume
  // the last other dashboard. Next goes home even from a secondary dashboard.
  assert(apply(s, Action::Previous) && s.view == View::Surf);
  assert(apply(s, Action::Back) && s.view == View::Prediction);
  assert(apply(s, Action::Previous) && s.view == View::Surf);
  assert(apply(s, Action::Next) && s.view == View::Dashboard);
  assert(apply(s, Action::Confirm) && s.view == View::Prediction);
  assert(apply(s, Action::Previous) && s.view == View::Outside);
  assert(step(0, 3, true) == 1 && step(2, 3, true) == 0 && step(0, 3, false) == 2);
  // A restored state is shown only when every field is in range.
  assert(valid(State{}) && valid(s));
  assert(valid(State{View::Surf, View::Surf, 0}));
  assert(valid(State{View::Sport, View::Surf, 0}));
  assert(valid(State{View::Wsl, View::Hourly, OTHER_COUNT - 1}));
  assert(!valid(State{View::Count, View::Dashboard, 0}));
  assert(!valid(State{View::Surf, View::Sport, 0}));
  assert(!valid(State{View::Surf, View::Hourly, OTHER_COUNT}));
  assert(!valid(State{View::ThenHere, View::Dashboard, OTHER_COUNT - 1, MAX_PAGES}));
  // The Gazette: Confirm and Back step through its sections before leaving it,
  // and any other view starts again at its first page.
  State g{View::Diary, View::Dashboard, OTHER_COUNT - 2};
  assert(apply(g, Action::Confirm, 3) && g.view == View::ThenHere && g.page == 0);
  assert(apply(g, Action::Confirm, 3) && g.view == View::ThenHere && g.page == 1);
  assert(apply(g, Action::Confirm, 3) && g.page == 2);
  assert(apply(g, Action::Back, 3) && g.view == View::ThenHere && g.page == 1);
  assert(apply(g, Action::Confirm, 3) && apply(g, Action::Confirm, 3) &&
         g.view == View::Sport && g.page == 0);
  assert(apply(g, Action::Back, 1) && g.view == View::ThenHere && g.page == 0);
  assert(apply(g, Action::Confirm, 2) && g.page == 1);
  assert(apply(g, Action::Next, 2) && g.view == View::Dashboard && g.page == 0);
  assert(apply(g, Action::Confirm, 1) && g.view == View::ThenHere);
  assert(apply(g, Action::Confirm, 1) && g.view == View::Sport);  // One section: no paging.
  assert(decodePrimary(3597) == Action::Back);
  assert(decodePrimary(2694) == Action::Confirm);
  assert(decodePrimary(1493) == Action::Previous);
  assert(decodePrimary(5) == Action::Next);
  assert(decodePrimary(4095) == Action::None);
  assert(decodeSecondary(2242) == Action::Previous);
  assert(decodeSecondary(5) == Action::Next);
  assert(decodeSecondary(4095) == Action::None);
  Debouncer d;
  // A reading that looks pressed from wake is ignored until a release is seen.
  assert(d.update(Action::Next, 1) == Action::None);
  assert(d.update(Action::Next, 36) == Action::None);
  assert(d.update(Action::Next, 500) == Action::None);
  assert(d.update(Action::None, 501) == Action::None);
  assert(d.update(Action::None, 536) == Action::None);
  assert(d.update(Action::Next, 537) == Action::None);
  assert(d.update(Action::Next, 572) == Action::Next);
  assert(d.update(Action::Next, 900) == Action::None);  // held: one action only
  assert(d.update(Action::None, 901) == Action::None);
  assert(d.update(Action::Confirm, 920) == Action::None);  // short release does not arm
  assert(d.update(Action::Confirm, 955) == Action::None);

  Debouncer released;
  assert(released.update(Action::None, 0) == Action::None);
  assert(released.update(Action::None, 35) == Action::None);
  assert(released.update(Action::Back, 40) == Action::None);
  assert(released.update(Action::Back, 75) == Action::Back);
}
