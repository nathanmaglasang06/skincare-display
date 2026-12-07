// Host test for Schedule.h:  g++ -std=c++20 -Isrc test/test_schedule.cpp -o /tmp/t && /tmp/t
#include <cassert>
#include <cstdio>
#include <cstring>

#include "Schedule.h"

using namespace skin;

int main() {
  const int32_t dec7 = parseDay("2026-12-07");
  char buf[16];
  formatDay(dec7, buf);
  assert(strcmp(buf, "2026-12-07") == 0);
  assert(weekday(dec7) == 1);  // Monday
  assert(parseDay("-") == NONE);
  assert(daysFromCivil(1970, 1, 1) == 0);

  ItemState tret;
  tret.every = 2;
  assert(viewOn(tret, dec7).due);  // never used

  markDone(tret, dec7 - 1);
  View v = viewOn(tret, dec7);
  assert(!v.due && v.daysSince == 1);  // rest night
  assert(viewOn(tret, dec7 + 1).due);

  markDone(tret, dec7);  // two nights running
  v = viewOn(tret, dec7);
  assert(v.doneToday && v.backToBack && !v.due);

  unmarkDone(tret, dec7);
  assert(tret.last == dec7 - 1);
  markDone(tret, dec7 - 5);  // older day doesn't move last back
  assert(tret.last == dec7 - 1);

  ItemState hair;  // no target
  markDone(hair, dec7 - 3);
  v = viewOn(hair, dec7);
  assert(!v.due && v.daysSince == 3);
  formatAgo(v.daysSince, buf, sizeof buf);
  assert(strcmp(buf, "3 days ago") == 0);

  puts("ok");
}
