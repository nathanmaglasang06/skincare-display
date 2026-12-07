#pragma once

// Draws the whole screen into a 1-bit panel framebuffer. No Arduino or
// hardware dependencies, so test/preview.cpp can render it on the host.

#include <cstdint>

#include "Schedule.h"

namespace screen {

enum class Mode {
  Asleep,  // the daily screen: no button hints
  Awake,   // interactive: hints beside each button
};

struct Data {
  Mode mode = Mode::Asleep;
  bool clockSet = true;
  int32_t today = 0;  // skin day
  const skin::ItemState* items = nullptr;  // skin::ITEM_COUNT, config::ITEMS order
  int battery = -1;   // percent, -1 unknown
  int pending = 0;    // presses not yet sent
  const char* note = nullptr;  // footer, right; a default when empty
};

constexpr int16_t WIDTH = 792;
constexpr int16_t HEIGHT = 528;

// fb is WIDTH x HEIGHT, MSB first, 1 = white, rows of widthBytes.
void draw(uint8_t* fb, int16_t widthBytes, const Data& d);

}  // namespace screen
