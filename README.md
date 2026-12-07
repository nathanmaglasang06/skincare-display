# skincare-display

Firmware for an Xteink X3 that shows tonight's tretinoin call, azelaic acid, and days since the last
hair wash and body exfoliation, and logs them to [skincare-log](https://github.com/nathanmaglasang06/skincare-log)
from its front buttons. Built on the [FreeInk SDK](https://github.com/Free-Ink/freeink-sdk) (submodule).

## How it behaves

Every boot is one short session ending in deep sleep; nothing runs for long.

- **Daily** at 4 am (the start of a skin day, `config.h`) a timer wakes it: a quick sync, a full
  redraw, back to sleep. If the server can't be reached it still redraws from its own state.
- **Power button**: the screen shows a hint beside each item. Press the button next to an item to
  log it for today; hold it 1.5 s to undo. Each press is sent at once (Wi-Fi on for a few seconds).
  Presses that can't be sent are kept and retried, and the footer says how many are waiting.
  After 45 s, or another press of power, it redraws without the hints and sleeps.

The clock (the X3's DS3231, in UTC) is set from the server on every sync.

## Build and flash

```sh
git submodule update --init
cp src/secrets.example.h src/secrets.h   # Wi-Fi, server URL and token
pio run -t upload                        # needs access to /dev/ttyACM0 (dialout group)
pio device monitor                       # serial log
```

`test/preview.sh` renders sample screens to `.pio/preview/*.png` on the PC;
`g++ -std=c++20 -Isrc test/test_schedule.cpp -o /tmp/t && /tmp/t` tests the day logic.

If a button logs the wrong row, change the `button` column of `ITEMS` in `src/config.h`.

To go back to CrossPoint, flash its firmware as usual (or restore a full backup with
`esptool write-flash 0 backup.bin`).
