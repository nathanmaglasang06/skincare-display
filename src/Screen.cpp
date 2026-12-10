#include "Screen.h"

#include <FreeInkUIDisplayTarget.h>

#include <cstdio>
#include <cstring>

#include "SkinBodyFont.h"
#include "SkinHeadFont.h"
#include "SkinSmallFont.h"
#include "SkinTitleFont.h"
#include "config.h"

using namespace freeink::ui;

namespace screen {
namespace {

constexpr int N = skin::ITEM_COUNT;
static_assert(sizeof(config::ITEMS) / sizeof(config::ITEMS[0]) == N);

enum Font : FontId { HEAD = 0, TITLE = 1, BODY = 2, SMALL = 3 };

constexpr int16_t W = WIDTH;
constexpr int16_t H = HEIGHT;
constexpr int16_t MARGIN = 28;
constexpr int16_t HEADER_H = 104;
constexpr int16_t FOOTER_H = 46;
constexpr int16_t ROW_H = (H - HEADER_H - FOOTER_H) / N;

int16_t i16(int v) { return static_cast<int16_t>(v); }

TextStyle style(Font font, TextAlign align = TextAlign::Left, Color color = Color::Black, uint8_t maxLines = 1) {
  TextStyle s;
  s.font = font;
  s.align = align;
  s.color = color;
  s.maxLines = maxLines;
  return s;
}

void checkMark(DisplayTarget& t, int16_t x, int16_t y, int16_t size, Color color) {
  const Paint p = Paint::solid(color);
  const Point a{i16(x + size * 22 / 100), i16(y + size * 52 / 100)};
  const Point b{i16(x + size * 43 / 100), i16(y + size * 73 / 100)};
  const Point c{i16(x + size * 79 / 100), i16(y + size * 28 / 100)};
  t.line(a, b, 7, p);
  t.line(b, c, 7, p);
}

const char* const WEEKDAYS[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
const char* const MONTHS[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};

void formatDate(int32_t day, char* buf, size_t n) {
  int y;
  unsigned m, d;
  skin::civilFromDays(day, y, m, d);
  snprintf(buf, n, "%s %u %s", WEEKDAYS[skin::weekday(day)], d, MONTHS[m - 1]);
}

// The line under the item's name.
void detailText(int i, int32_t today, uint8_t every, const skin::View& v, char* buf, size_t n) {
  const config::ItemConfig& c = config::ITEMS[i];
  char ago[24];
  skin::formatAgo(v.daysSince, ago, sizeof ago);
  if (v.doneToday) {
    snprintf(buf, n, "%s", v.backToBack ? "Done - but also last night!" : every == 0 ? "Done today" : "");
    if (!*buf) snprintf(buf, n, "Done %s", c.when);
  } else if (every == 0) {
    if (v.daysSince < 0) {
      snprintf(buf, n, "Not logged yet");
    } else {
      char date[24];
      formatDate(today - v.daysSince, date, sizeof date);
      snprintf(buf, n, "%s %s (%s)", c.lastVerb, date, ago);
    }
  } else if (v.due) {
    if (v.daysSince < 0)
      snprintf(buf, n, "Due %s", c.when);
    else
      snprintf(buf, n, "Due %s - used %s", c.when, ago);
  } else {
    snprintf(buf, n, "%s - used %s", c.off, ago);
  }
}

}  // namespace

void draw(uint8_t* fb, int16_t widthBytes, const Data& d) {
  memset(fb, 0xFF, static_cast<size_t>(widthBytes) * H);
  DisplayTarget target(fb, W, H, widthBytes, Orientation::LandscapeCounterClockwise);
  target.setFont(HEAD, kSkinHeadFont);
  target.setFont(TITLE, kSkinTitleFont);
  target.setFont(BODY, kSkinBodyFont);
  target.setFont(SMALL, kSkinSmallFont);
  const Paint black = Paint::solid(Color::Black);

  if (!d.clockSet) {
    target.text(Rect{MARGIN, 150, i16(W - 2 * MARGIN), 90}, "CLOCK NOT SET", style(HEAD));
    target.text(Rect{MARGIN, 260, i16(W - 2 * MARGIN), 120},
                d.note && *d.note ? d.note
                                  : "Couldn't get the time from the server. Check the Wi-Fi settings, "
                                    "then press the power button to try again.",
                style(BODY, TextAlign::Left, Color::Black, 3));
    return;
  }

  skin::View views[N];
  for (int i = 0; i < N; ++i) views[i] = skin::viewOn(d.items[i], d.today);

  // Header: tonight's tretinoin call, white on black.
  target.fill(Rect{0, 0, W, HEADER_H}, black);
  const char* head = views[0].doneToday ? "TRETINOIN DONE" : views[0].due ? "TRETINOIN TONIGHT" : "FACE WASH NIGHT";
  target.text(Rect{MARGIN, 10, i16(W - 2 * MARGIN), i16(HEADER_H - 10)}, head,
              style(HEAD, TextAlign::Left, Color::White));

  for (int i = 0; i < N; ++i) {
    const int16_t y = i16(HEADER_H + i * ROW_H);
    const skin::View& v = views[i];
    const uint8_t every = d.items[i].every;
    if (i > 0) target.line(Point{MARGIN, y}, Point{i16(W - MARGIN), y}, 1, black);

    // Status box: a tick when done, a heavy outline when due, days since for
    // items without a target.
    const int16_t box = 56;
    const int16_t bx = MARGIN;
    const int16_t by = i16(y + (ROW_H - box) / 2);
    if (v.doneToday) {
      target.fill(Rect{bx, by, box, box}, black, 10);
      checkMark(target, bx, by, box, Color::White);
    } else if (every == 0) {
      char days[8];
      if (v.daysSince < 0)
        snprintf(days, sizeof days, "-");
      else
        snprintf(days, sizeof days, "%dd", v.daysSince);
      target.stroke(Rect{bx, by, box, box}, black, 2, 10);
      target.text(Rect{bx, i16(by + 11), box, 34}, days, style(BODY, TextAlign::Center));
    } else {
      target.stroke(Rect{bx, by, box, box}, black, v.due ? 6 : 2, 10);
    }

    const int16_t tx = i16(bx + box + 22);
    const int16_t textW = i16(W - tx - (d.mode == Mode::Asleep ? MARGIN : 170));
    target.text(Rect{tx, i16(y + 10), textW, 42}, config::ITEMS[i].label, style(TITLE));
    char detail[64];
    detailText(i, d.today, every, v, detail, sizeof detail);
    target.text(Rect{tx, i16(y + 52), textW, 34}, detail, style(BODY));

    // Hint pill beside the physical button on the right edge.
    if (d.mode == Mode::Awake) {
      const int16_t pw = 124, ph = 44;
      const int16_t px = i16(W - MARGIN - 18 - pw);
      const int16_t py = i16(y + (ROW_H - ph) / 2);
      target.fill(Rect{px, py, pw, ph}, black, 22);
      target.text(Rect{px, i16(py + 9), pw, 28}, v.doneToday ? "hold: undo" : "press: log",
                  style(SMALL, TextAlign::Center, Color::White));
      const int16_t cy = i16(py + ph / 2);
      target.triangle(Point{i16(W - MARGIN - 8), cy}, Point{i16(W - MARGIN + 8), i16(cy - 10)},
                      Point{i16(W - MARGIN + 8), i16(cy + 10)}, black);
    }
  }

  // Footer: date, battery and unsent presses on the left; status on the right.
  const int16_t fy = i16(H - FOOTER_H);
  target.line(Point{0, fy}, Point{W, fy}, 2, black);
  char left[96];
  int len = 0;
  char date[24];
  formatDate(d.today, date, sizeof date);
  len += snprintf(left + len, sizeof left - len, "%s", date);
  if (d.battery >= 0)
    len += snprintf(left + len, sizeof left - len, "   %d%%%s", d.battery, d.battery <= 15 ? " - charge me" : "");
  if (d.pending > 0) snprintf(left + len, sizeof left - len, "   %d not sent", d.pending);
  target.text(Rect{MARGIN, i16(fy + 10), i16(W / 2), 28}, left, style(SMALL));

  const char* right = d.note && *d.note ? d.note
                      : d.mode == Mode::Asleep ? "Press power to log"
                                               : "Power button: sleep";
  target.text(Rect{i16(W / 2), i16(fy + 10), i16(W / 2 - MARGIN), 28}, right, style(SMALL, TextAlign::Right));
}

}  // namespace screen
