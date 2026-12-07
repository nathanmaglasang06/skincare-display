#pragma once

// Day arithmetic and item state, free of Arduino so it can be tested on the
// host (test/test_schedule.cpp).

#include <cstdint>
#include <cstdio>

namespace skin {

constexpr int32_t NONE = INT32_MIN;  // never done
constexpr int ITEM_COUNT = 4;

// Days since 1970-01-01 for a civil date (Howard Hinnant's days_from_civil).
inline int32_t daysFromCivil(int y, unsigned m, unsigned d) {
  y -= m <= 2;
  const int era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = static_cast<unsigned>(y - era * 400);
  const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + static_cast<int32_t>(doe) - 719468;
}

inline void civilFromDays(int32_t z, int& y, unsigned& m, unsigned& d) {
  z += 719468;
  const int32_t era = (z >= 0 ? z : z - 146096) / 146097;
  const unsigned doe = static_cast<unsigned>(z - era * 146097);
  const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  const unsigned mp = (5 * doy + 2) / 153;
  d = doy - (153 * mp + 2) / 5 + 1;
  m = mp < 10 ? mp + 3 : mp - 9;
  y = static_cast<int>(yoe) + era * 400 + (m <= 2);
}

// Day of the week, 0 = Sunday.
inline int weekday(int32_t day) { return static_cast<int>(((day % 7) + 11) % 7); }

// "YYYY-MM-DD" into buf (11 bytes).
inline void formatDay(int32_t day, char* buf) {
  int y;
  unsigned m, d;
  civilFromDays(day, y, m, d);
  snprintf(buf, 11, "%04d-%02u-%02u", y, m, d);
}

// Parses "YYYY-MM-DD"; "-" or anything else gives NONE.
inline int32_t parseDay(const char* s) {
  int y;
  unsigned m, d;
  if (!s || sscanf(s, "%4d-%2u-%2u", &y, &m, &d) != 3 || m < 1 || m > 12 || d < 1 || d > 31) return NONE;
  return daysFromCivil(y, m, d);
}

struct ItemState {
  int32_t last = NONE;  // last day done
  int32_t prev = NONE;  // the day before that, for undo while offline
  uint8_t every = 0;    // target interval in days, 0 = none
};

inline void markDone(ItemState& s, int32_t day) {
  if (s.last != NONE && day <= s.last) return;  // already done, or an older day
  s.prev = s.last;
  s.last = day;
}

inline void unmarkDone(ItemState& s, int32_t day) {
  if (s.last != day) return;
  s.last = s.prev;
  s.prev = NONE;
}

struct View {
  bool doneToday = false;
  bool due = false;         // has a target, not done today, interval passed
  int daysSince = -1;       // -1 never
  bool backToBack = false;  // done today and also within the interval before
};

inline View viewOn(const ItemState& s, int32_t today) {
  View v;
  // An entry dated after "today" (clock moved back) counts as today.
  if (s.last != NONE) v.daysSince = s.last >= today ? 0 : static_cast<int>(today - s.last);
  v.doneToday = s.last != NONE && s.last >= today;
  v.due = s.every > 0 && !v.doneToday && (s.last == NONE || v.daysSince >= s.every);
  v.backToBack = v.doneToday && s.every > 1 && s.prev != NONE && today - s.prev < s.every;
  return v;
}

// "today", "yesterday", "3 days ago", "never" into buf.
inline void formatAgo(int daysSince, char* buf, size_t n) {
  if (daysSince < 0)
    snprintf(buf, n, "never");
  else if (daysSince == 0)
    snprintf(buf, n, "today");
  else if (daysSince == 1)
    snprintf(buf, n, "yesterday");
  else
    snprintf(buf, n, "%d days ago", daysSince);
}

}  // namespace skin
