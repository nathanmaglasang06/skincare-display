#pragma once

#include <cstdint>

// Display pins shared by the X3 and X4 (same as CrossPoint's HalGPIO.h).
#define EPD_SCLK 8
#define EPD_MOSI 10
#define EPD_CS 21
#define EPD_DC 4
#define EPD_RST 5
#define EPD_BUSY 6
#define SPI_MISO 7

namespace config {

// POSIX TZ string for Australia/Sydney. The RTC keeps UTC.
constexpr const char* TZ = "AEST-10AEDT,M10.1.0,M4.1.0/3";

// A skin day starts at this hour, so tretinoin at 1 am still counts for the
// evening before. Must match the server's DAY_START_HOUR. The screen also
// redraws at this time each day.
constexpr int DAY_START_HOUR = 4;

// Interactive mode (after the power button) ends after this long without a press.
constexpr unsigned long IDLE_MS = 45000;
// Hold a button this long to undo today's entry instead of logging it.
constexpr unsigned long UNDO_HOLD_MS = 1500;
constexpr unsigned long WIFI_TIMEOUT_MS = 12000;

// Items in screen order, top to bottom. IDs match the server; `every` is the
// default target interval until the server sends its own.
struct ItemConfig {
  const char* id;
  const char* label;
  const char* when;      // "Due tonight", "Done this morning"
  const char* off;       // days it isn't due ("Face wash night"); items with every > 1
  const char* lastVerb;  // items without a target: "Last washed Mon 7 Dec"
  uint8_t every;
  uint8_t button;  // InputManager button that logs it (see BTN_* below)
};

// InputManager's button indices (checked against it in main.cpp).
constexpr uint8_t BTN_BACK = 0, BTN_CONFIRM = 1, BTN_LEFT = 2, BTN_RIGHT = 3;

// Landscape, the panel's native orientation: the front buttons run down the
// right-hand edge. If a press lands on the wrong row, swap the buttons here.
constexpr ItemConfig ITEMS[] = {
    {"tret", "Tretinoin", "tonight", "Face wash night", "Last used", 2, BTN_RIGHT},
    {"azelaic", "Azelaic acid", "today", "Not due", "Last used", 1, BTN_LEFT},
    {"hair", "Hair wash", "today", "Not due", "Last washed", 0, BTN_CONFIRM},
    {"bodytret", "Body tretinoin", "this morning", "Not due", "Last used", 1, BTN_BACK},
};

}  // namespace config
