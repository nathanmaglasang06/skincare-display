// Skincare display for the Xteink X3.
//
// Every boot is one short session that ends in deep sleep:
//
//  - Timer wake (daily, at config::DAY_START_HOUR): try a quick sync with the
//    server, redraw, sleep until the next day starts.
//  - Power button, reset or first boot: draw, sync, then wait for presses.
//    Each front button logs one item for today (hold it to undo). After
//    config::IDLE_MS without a press, or on the power button, redraw without
//    the button hints and sleep.
//
// The screen is drawn from state kept in NVS, so the display works without
// the server. Presses that couldn't be sent wait in a queue (also in NVS) and
// go out with the next sync. The server's answer to each sync replaces the
// local state and sets the clock.

#include <Arduino.h>
#include <BatteryMonitor.h>
#include <BoardConfig.h>
#include <FreeInkDisplay.h>
#include <HTTPClient.h>
#include <InputManager.h>
#include <PowerManager.h>
#include <Preferences.h>
#include <Rtc.h>
#include <SPI.h>
#include <WiFi.h>
#include <XteinkDetect.h>
#include <esp_sleep.h>
#include <time.h>

#include "Schedule.h"
#include "Screen.h"
#include "config.h"

#if __has_include("secrets.h")
#include "secrets.h"
#else
#error "Copy src/secrets.example.h to src/secrets.h and fill it in"
#endif

using skin::ItemState;
using skin::NONE;

namespace {

constexpr int N = skin::ITEM_COUNT;
static_assert(config::BTN_BACK == InputManager::BTN_BACK && config::BTN_CONFIRM == InputManager::BTN_CONFIRM &&
              config::BTN_LEFT == InputManager::BTN_LEFT && config::BTN_RIGHT == InputManager::BTN_RIGHT);

freeink::FreeInkDisplay display(EPD_SCLK, EPD_MOSI, EPD_CS, EPD_DC, EPD_RST, EPD_BUSY);
InputManager input;
Rtc rtc;
Preferences prefs;

// ---- persistent state (NVS) ----

ItemState items[N];

struct Pending {
  uint8_t item;
  uint8_t undo;
  int32_t day;
  uint32_t at;  // unix seconds of the press, 0 if the clock wasn't set
};
constexpr int MAX_PENDING = 24;
Pending pending[MAX_PENDING];
int pendingCount = 0;
uint32_t lastSync = 0;  // unix seconds of the last successful sync

void loadState() {
  prefs.begin("skin", true);
  for (int i = 0; i < N; ++i) {
    items[i].every = config::ITEMS[i].every;
    char key[12];
    snprintf(key, sizeof key, "i%d", i);
    if (prefs.getBytesLength(key) == sizeof(ItemState)) prefs.getBytes(key, &items[i], sizeof(ItemState));
  }
  pendingCount = prefs.getBytes("pending", pending, sizeof pending) / sizeof(Pending);
  lastSync = prefs.getUInt("sync", 0);
  prefs.end();
}

void saveState() {
  prefs.begin("skin", false);
  for (int i = 0; i < N; ++i) {
    char key[12];
    snprintf(key, sizeof key, "i%d", i);
    prefs.putBytes(key, &items[i], sizeof(ItemState));
  }
  if (pendingCount > 0)
    prefs.putBytes("pending", pending, pendingCount * sizeof(Pending));
  else
    prefs.remove("pending");
  prefs.putUInt("sync", lastSync);
  prefs.end();
}

// ---- clock ----

bool clockSet = false;

time_t epochFromUtc(const Rtc::DateTime& dt) {
  return static_cast<time_t>(skin::daysFromCivil(dt.year, dt.month, dt.day)) * 86400 + dt.hour * 3600L +
         dt.minute * 60L + dt.second;
}

time_t now() {
  Rtc::DateTime dt;
  if (!rtc.present() || !rtc.now(dt) || dt.year < 2025) {
    clockSet = false;
    return 0;
  }
  clockSet = true;
  return epochFromUtc(dt);
}

void setClock(time_t t) {
  struct tm tm;
  gmtime_r(&t, &tm);
  Rtc::DateTime dt;
  dt.year = tm.tm_year + 1900;
  dt.month = tm.tm_mon + 1;
  dt.day = tm.tm_mday;
  dt.hour = tm.tm_hour;
  dt.minute = tm.tm_min;
  dt.second = tm.tm_sec;
  dt.weekday = tm.tm_wday;
  if (rtc.set(dt)) clockSet = true;
}

// The skin day containing t: the local date, minus one before DAY_START_HOUR.
int32_t skinDay(time_t t) {
  struct tm tm;
  localtime_r(&t, &tm);
  int32_t day = skin::daysFromCivil(tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday);
  return tm.tm_hour < config::DAY_START_HOUR ? day - 1 : day;
}

// Seconds until the next skin day starts (a little after, so it's surely past).
uint32_t secondsUntilNextDay(time_t t) {
  struct tm tm;
  localtime_r(&t, &tm);
  tm.tm_hour = config::DAY_START_HOUR;
  tm.tm_min = 0;
  tm.tm_sec = 30;
  tm.tm_isdst = -1;
  time_t next = mktime(&tm);
  if (next <= t + 60) {
    tm.tm_mday += 1;
    tm.tm_isdst = -1;
    next = mktime(&tm);
  }
  return static_cast<uint32_t>(next - t);
}

int battery() {
  static const BatteryMonitor monitor;
  uint16_t p = 0;
  return monitor.readPercentageChecked(p) ? p : -1;
}

// ---- server sync ----

enum class SyncResult { Ok, NoWifi, ServerError, NotConfigured };
SyncResult lastResult = SyncResult::Ok;
bool synced = false;  // a sync succeeded this session

// Applies a SKIN1 state response. Returns false if it isn't one.
bool applyState(const String& body) {
  if (!body.startsWith("SKIN1\n")) return false;
  int start = 0;
  while (start < static_cast<int>(body.length())) {
    int end = body.indexOf('\n', start);
    if (end < 0) end = body.length();
    const String line = body.substring(start, end);
    start = end + 1;
    char id[16], last[16];
    unsigned every;
    unsigned long long serverNow;
    if (sscanf(line.c_str(), "now %llu", &serverNow) == 1) {
      const time_t local = now();
      const time_t remote = static_cast<time_t>(serverNow);
      if (!clockSet || llabs(static_cast<long long>(remote - local)) > 2) setClock(remote);
    } else if (sscanf(line.c_str(), "item %15s %u %15s", id, &every, last) == 3) {
      for (int i = 0; i < N; ++i) {
        if (strcmp(id, config::ITEMS[i].id) != 0) continue;
        items[i].last = skin::parseDay(last);
        items[i].prev = NONE;
        items[i].every = static_cast<uint8_t>(every);
      }
    }
  }
  return true;
}

void applyLocal(const Pending& p) {
  if (p.undo)
    skin::unmarkDone(items[p.item], p.day);
  else
    skin::markDone(items[p.item], p.day);
}

bool wifiUp(void (*poll)()) {
  if (WiFi.status() == WL_CONNECTED) return true;
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  // As CrossPoint does: look on every channel and pick the strongest AP.
  WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
  WiFi.setSortMethod(WIFI_CONNECT_AP_BY_SIGNAL);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  const unsigned long start = millis();
  wl_status_t last = WL_IDLE_STATUS;
  while (WiFi.status() != WL_CONNECTED && millis() - start < config::WIFI_TIMEOUT_MS) {
    if (WiFi.status() != last) {
      last = WiFi.status();
      Serial.printf("[wifi] %lu ms: status %d\n", millis() - start, static_cast<int>(last));
    }
    if (poll) poll();
    delay(20);
  }
  if (WiFi.status() == WL_CONNECTED) {
    WiFi.setSleep(false);  // modem sleep can stall requests for seconds
    Serial.printf("[wifi] connected in %lu ms, RSSI %d\n", millis() - start, WiFi.RSSI());
    return true;
  }
  // Log what is in range (the C3 only sees 2.4 GHz networks).
  Serial.printf("[wifi] no connection to \"%s\": status %d\n", WIFI_SSID, static_cast<int>(WiFi.status()));
  WiFi.disconnect();
  const int n = WiFi.scanNetworks();
  Serial.printf("[wifi] scan: %d networks\n", n);
  for (int i = 0; i < n; ++i)
    Serial.printf("[wifi]   %s ch%d %ddBm\n", WiFi.SSID(i).c_str(), WiFi.channel(i), WiFi.RSSI(i));
  WiFi.scanDelete();
  return false;
}

void wifiDown() {
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
}

// Sends queued presses (oldest first), or fetches the state when there are
// none. `poll` runs while waiting for Wi-Fi so presses aren't missed.
SyncResult sync(void (*poll)()) {
  if (strlen(WIFI_SSID) == 0 || strlen(SKIN_URL) == 0) return SyncResult::NotConfigured;
  if (!wifiUp(poll)) {
    wifiDown();
    return SyncResult::NoWifi;
  }
  const int bat = battery();
  SyncResult result = SyncResult::Ok;
  bool gotState = false;
  HTTPClient http;
  http.setTimeout(8000);
  http.setConnectTimeout(5000);

  while (pendingCount > 0) {
    const Pending& p = pending[0];
    char day[11];
    skin::formatDay(p.day, day);
    char form[192];
    snprintf(form, sizeof form, "item=%s&day=%s&at=%lu&bat=%d&token=%s", config::ITEMS[p.item].id, day,
             static_cast<unsigned long>(p.at), bat, SKIN_TOKEN);
    http.begin(String(SKIN_URL) + (p.undo ? "/api/undo" : "/api/log"));
    http.addHeader("Content-Type", "application/x-www-form-urlencoded");
    const int code = http.POST(form);
    const String body = code > 0 ? http.getString() : String();
    http.end();
    if (code == 200 || (code >= 400 && code < 500)) {
      // Done, or rejected for good (a 4xx won't succeed on a retry either).
      if (code != 200) Serial.printf("[sync] dropped %s %s: %d %s\n", config::ITEMS[p.item].id, day, code, body.c_str());
      memmove(pending, pending + 1, (pendingCount - 1) * sizeof(Pending));
      --pendingCount;
      if (code == 200 && applyState(body)) gotState = true;
    } else {
      Serial.printf("[sync] %s failed: %d\n", config::ITEMS[p.item].id, code);
      result = SyncResult::ServerError;
      break;
    }
  }
  if (result == SyncResult::Ok && !gotState) {
    char url[128];
    snprintf(url, sizeof url, "%s/api/state?bat=%d", SKIN_URL, bat);
    http.begin(url);
    const int code = http.GET();
    if (code != 200 || !applyState(http.getString())) result = SyncResult::ServerError;
    http.end();
  }
  wifiDown();
  // The server's state doesn't include presses still queued: replay them.
  for (int i = 0; i < pendingCount; ++i) applyLocal(pending[i]);
  if (result == SyncResult::Ok) {
    lastSync = static_cast<uint32_t>(now());
    synced = true;
  }
  saveState();
  return result;
}

// ---- drawing ----

using screen::Mode;

void draw(Mode mode, time_t t, const char* note) {
  screen::Data d;
  d.mode = mode;
  d.clockSet = clockSet;
  d.today = clockSet ? skinDay(t) : 0;
  d.items = items;
  d.battery = battery();
  d.pending = pendingCount;
  d.note = note;
  screen::draw(display.getFrameBuffer(), display.getDisplayWidthBytes(), d);
}

const char* syncNote(SyncResult r) {
  switch (r) {
    case SyncResult::NoWifi:
      return "Offline - Wi-Fi not found";
    case SyncResult::ServerError:
      return "Offline - server didn't answer";
    case SyncResult::NotConfigured:
      return "Offline - no server set";
    default:
      return "";
  }
}

// ---- sleep ----

[[noreturn]] void sleepNow() {
  const time_t t = now();
  draw(Mode::Asleep, t, lastResult == SyncResult::Ok ? "" : syncNote(lastResult));
  display.displayBuffer(freeink::FreeInkDisplay::FULL_REFRESH);
  display.deepSleep();
  wifiDown();
  // Daily redraw; without a clock, retry hourly in case Wi-Fi comes back.
  const uint64_t seconds = clockSet ? secondsUntilNextDay(t) : 3600;
  Serial.printf("[sleep] %llu s\n", static_cast<unsigned long long>(seconds));
  Serial.flush();
  esp_sleep_enable_timer_wakeup(seconds * 1000000ULL);
  freeink::PowerManager::powerDownRailsForSleep();
  freeink::PowerManager::waitForPowerButtonRelease();
  freeink::PowerManager::armPowerButtonWakeup();
  freeink::PowerManager::deepSleep();
}

// ---- interactive session ----

// Presses seen while busy (Wi-Fi, HTTP), handled afterwards.
struct Press {
  uint8_t button;
  bool held;
};
Press queued[8];
int queuedCount = 0;
bool powerArmed = false;  // the power button that woke us has been released
bool powerPressed = false;

void pollInput() {
  input.update();
  if (!input.isPressed(InputManager::BTN_POWER)) powerArmed = true;
  if (powerArmed && input.wasPressed(InputManager::BTN_POWER)) powerPressed = true;
  for (uint8_t b : {InputManager::BTN_BACK, InputManager::BTN_CONFIRM, InputManager::BTN_LEFT, InputManager::BTN_RIGHT,
                    InputManager::BTN_UP, InputManager::BTN_DOWN}) {
    if (input.wasReleased(b) && queuedCount < 8) {
      queued[queuedCount++] = Press{b, input.getHeldTime() >= config::UNDO_HOLD_MS};
    }
  }
}

// Turns a press into a queued log or undo. Returns a note for the footer.
const char* handlePress(const Press& press, time_t t) {
  int item = -1;
  for (int i = 0; i < N; ++i)
    if (config::ITEMS[i].button == press.button) item = i;
  if (item < 0) return nullptr;
  const int32_t today = skinDay(t);
  const bool done = skin::viewOn(items[item], today).doneToday;
  if (press.held != done) return press.held ? "Nothing to undo" : "Already logged";
  if (pendingCount == MAX_PENDING) return "Queue full - sync first";
  pending[pendingCount] = Pending{static_cast<uint8_t>(item), press.held, today, static_cast<uint32_t>(t)};
  applyLocal(pending[pendingCount]);
  ++pendingCount;
  saveState();
  return press.held ? "Undone" : "Logged";
}

[[noreturn]] void interactive() {
  time_t t = now();
  draw(Mode::Awake, t, clockSet ? "Syncing..." : "Getting the time...");
  display.displayBuffer(freeink::FreeInkDisplay::FULL_REFRESH);

  lastResult = sync(pollInput);
  t = now();
  draw(Mode::Awake, t, syncNote(lastResult));
  display.displayBuffer(freeink::FreeInkDisplay::FAST_REFRESH);

  unsigned long lastActivity = millis();
  while (millis() - lastActivity < config::IDLE_MS && !powerPressed) {
    pollInput();
    if (queuedCount == 0) {
      delay(10);
      continue;
    }
    lastActivity = millis();
    if (!clockSet) {  // can't date a press without a clock; a press retries the sync
      queuedCount = 0;
      lastResult = sync(pollInput);
      draw(Mode::Awake, now(), syncNote(lastResult));
      display.displayBuffer(freeink::FreeInkDisplay::FAST_REFRESH);
      continue;
    }
    const char* note = nullptr;
    for (int i = 0; i < queuedCount; ++i) {
      const char* n = handlePress(queued[i], t);
      if (n) note = n;
    }
    queuedCount = 0;
    if (!note) continue;  // a button with no item
    draw(Mode::Awake, t, note);
    display.displayBuffer(freeink::FreeInkDisplay::FAST_REFRESH);
    if (pendingCount > 0) lastResult = sync(pollInput);
    t = now();
    if (lastResult != SyncResult::Ok) note = syncNote(lastResult);
    else if (strcmp(note, "Logged") == 0 || strcmp(note, "Undone") == 0) note = "Saved";
    draw(Mode::Awake, t, note);
    display.displayBuffer(freeink::FreeInkDisplay::FAST_REFRESH);
    lastActivity = millis();
  }
  sleepNow();
}

}  // namespace

void setup() {
  Serial.begin(115200);
  setenv("TZ", config::TZ, 1);
  tzset();

  const bool isX3 = freeink::selectXteinkDevice();
  if (isX3) display.setDisplayX3();
  SPI.begin(EPD_SCLK, SPI_MISO, EPD_MOSI, EPD_CS);
  display.begin();
  input.begin();
  rtc.begin();
  loadState();

  const auto cause = esp_sleep_get_wakeup_cause();
  Serial.printf("[boot] X3=%d wake=%d rtc=%d pending=%d\n", isX3, static_cast<int>(cause), rtc.present(), pendingCount);

  if (cause == ESP_SLEEP_WAKEUP_TIMER) {
    // Daily redraw. A failed sync only means the screen uses local state.
    lastResult = sync(nullptr);
    sleepNow();
  }
  interactive();
}

void loop() {}
