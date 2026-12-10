// Renders sample screens to PBM files on the host:
//   test/preview.sh  ->  .pio/preview/*.png
#include <cstdio>
#include <cstring>
#include <string>

#include "Screen.h"

using namespace skin;

static void write(const char* path, const uint8_t* fb, int wb) {
  FILE* f = fopen(path, "wb");
  fprintf(f, "P4\n%d %d\n", screen::WIDTH, screen::HEIGHT);
  // PBM: 1 = black; the framebuffer has 1 = white.
  for (int i = 0; i < wb * screen::HEIGHT; ++i) fputc(~fb[i] & 0xFF, f);
  fclose(f);
}

int main(int argc, char** argv) {
  const std::string dir = argc > 1 ? argv[1] : ".";
  static uint8_t fb[99 * 528];
  const int32_t today = parseDay("2026-12-07");
  ItemState items[ITEM_COUNT];
  items[0].every = 2;
  items[1].every = 1;
  items[3].every = 1;
  items[0].last = today - 2;
  items[1].last = today - 1;
  items[2].last = today - 3;
  items[3].last = today - 1;

  screen::Data d;
  d.today = today;
  d.items = items;
  d.battery = 64;
  screen::draw(fb, 99, d);
  write((dir + "/1-asleep-due.pbm").c_str(), fb, 99);

  items[0].prev = items[0].last;
  items[0].last = today;
  items[1].last = today;
  d.mode = screen::Mode::Awake;
  d.note = "Saved";
  screen::draw(fb, 99, d);
  write((dir + "/2-awake-logged.pbm").c_str(), fb, 99);

  items[0].last = today - 1;
  items[0].prev = NONE;
  items[1].last = today - 1;
  items[2].last = today - 4;
  items[3].last = today;
  d.mode = screen::Mode::Asleep;
  d.pending = 2;
  d.battery = 12;
  d.note = "Offline - Wi-Fi not found";
  screen::draw(fb, 99, d);
  write((dir + "/3-rest-offline.pbm").c_str(), fb, 99);

  d.clockSet = false;
  d.note = nullptr;
  screen::draw(fb, 99, d);
  write((dir + "/4-no-clock.pbm").c_str(), fb, 99);
}
