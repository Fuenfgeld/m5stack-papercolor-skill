// buttons, SHT40, RX8130CE RTC, RGB LEDs and battery, no Wi-Fi.
//
// Serial log (USB CDC, 115200): one "t=<ms> evt=<name> key=value ..." line per event.
//   evt=button btn=A|B|C|PWR action=pressed|released|click|hold|clicks count=N
//   evt=sensor ok=1 temp_c=.. rh_pct=..     evt=rtc_now value=YYYY-MM-DDTHH:MM:SS wd=0..6
//   evt=battery mv=.. pct=..                evt=led led0=.. led1=..
//   evt=led_hold hold=0|1
// Button A click redraws the dashboard (~15 s refresh). The LEDs step every second.
// Button B click toggles LED hold (freeze the colour pair) and redraws; button C click
// holds and advances one pair and redraws, so the panel names the colours the LEDs show.
// Serial commands (newline-terminated):
//   settime YYYY-MM-DD HH:MM:SS   set the RTC
//   read                          log sensor / RTC / battery now
//   draw                          redraw the dashboard (same as button A)
#include <M5Unified.h>

#include "dashboard.h"
#include "kvlog.h"
#include "leds.h"
#include "rtc_clock.h"
#include "sht40.h"

namespace {

constexpr uint32_t kSensorPeriodMs = 10000;
constexpr uint32_t kLedPeriodMs = 1000;
constexpr uint8_t kLedBrightness = 40;

char gLastButton[24] = "-";

void logReadings(dashboard::Values* v) {
  sht40::Reading r{};
  v->shtOk = sht40::read(&r);
  v->temperatureC = r.temperatureC;
  v->humidityPct = r.humidityPct;
  if (v->shtOk) kvlog("sensor", "ok=1 temp_c=%.2f rh_pct=%.2f", r.temperatureC, r.humidityPct);
  else kvlog("sensor", "ok=0 error=i2c_or_crc");

  m5::rtc_datetime_t dt;
  if (clock_rtc::now(&dt)) {
    clock_rtc::format(dt, v->time, sizeof(v->time));
    kvlog("rtc_now", "value=%s wd=%d", v->time, dt.date.weekDay);
  } else {
    snprintf(v->time, sizeof(v->time), "RTC error");
    kvlog("rtc_now", "ok=0");
  }

  v->batteryMv = M5.Power.getBatteryVoltage();
  v->batteryPct = M5.Power.getBatteryLevel();
  kvlog("battery", "mv=%d pct=%d", v->batteryMv, v->batteryPct);
}

// Screen values: sensors plus the last button event and the LED pair being shown.
void collectForScreen(dashboard::Values* v) {
  logReadings(v);
  snprintf(v->lastButton, sizeof(v->lastButton), "%s", gLastButton);
  char names[32];
  leds::currentNames(names, sizeof(names));
  snprintf(v->leds, sizeof(v->leds), "%s%s", names, leds::held() ? " (held)" : " (cycling)");
}

void noteButton(const char* name, const char* action) {
  snprintf(gLastButton, sizeof(gLastButton), "%s %s", name, action);
}

void pollButtons() {
  struct Named {
    m5::Button_Class& btn;
    const char* name;
  };
  Named buttons[] = {{M5.BtnA, "A"}, {M5.BtnB, "B"}, {M5.BtnC, "C"}, {M5.BtnPWR, "PWR"}};
  for (auto& b : buttons) {
    if (b.btn.wasPressed()) kvlog("button", "btn=%s action=pressed", b.name);
    if (b.btn.wasReleased()) kvlog("button", "btn=%s action=released", b.name);
    if (b.btn.wasClicked()) {
      kvlog("button", "btn=%s action=click", b.name);
      noteButton(b.name, "click");
    }
    if (b.btn.wasHold()) {
      kvlog("button", "btn=%s action=hold", b.name);
      noteButton(b.name, "hold");
    }
    if (b.btn.wasDecideClickCount()) {
      kvlog("button", "btn=%s action=clicks count=%u", b.name, b.btn.getClickCount());
    }
  }
  if (M5.BtnA.wasClicked()) dashboard::request("button_A");
  if (M5.BtnB.wasClicked()) {
    leds::setHold(!leds::held());
    dashboard::request("button_B");
  }
  if (M5.BtnC.wasClicked()) {
    leds::setHold(true);
    leds::step();
    dashboard::request("button_C");
  }
}

void pollSerial() {
  static char line[64];
  static size_t len = 0;
  while (Serial.available()) {
    const int c = Serial.read();
    if (c != '\n' && c != '\r') {
      if (len < sizeof(line) - 1) line[len++] = static_cast<char>(c);
      continue;
    }
    if (len == 0) continue;
    line[len] = '\0';
    len = 0;
    kvlog("serial_cmd", "text=\"%s\"", line);
    if (strncmp(line, "settime ", 8) == 0) {
      clock_rtc::setFromString(line + 8, "serial");
    } else if (strcmp(line, "read") == 0) {
      dashboard::Values v{};
      logReadings(&v);
    } else if (strcmp(line, "draw") == 0) {
      dashboard::request("serial");
    } else {
      kvlog("serial_cmd", "error=unknown");
    }
  }
}

}  // namespace

void setup() {
  auto cfg = M5.config();
  cfg.serial_baudrate = 115200;
  cfg.clear_display = false;  // true blocks begin() for ~31 s
  M5.begin(cfg);
  const uint32_t w0 = millis();
  while (!Serial && millis() - w0 < 2000) delay(10);
  kvlog("boot", "firmware=papercolor-buttons-sensors version=0.2.0 board=%d", static_cast<int>(M5.getBoard()));

  dashboard::begin();
  for (uint8_t addr : {sht40::kAddress, static_cast<uint8_t>(0x32), static_cast<uint8_t>(0x6E)}) {
    kvlog("i2c_probe", "addr=0x%02X present=%d", addr, M5.In_I2C.scanID(addr));
  }
  uint32_t serial = 0;
  const bool shtOk = sht40::begin(&serial);
  kvlog("sht40", "ok=%d serial=0x%08lX", shtOk, (unsigned long)serial);
  clock_rtc::begin();
  leds::begin(kLedBrightness);
  dashboard::Values v{};
  logReadings(&v);
}

void loop() {
  M5.update();
  pollButtons();
  pollSerial();
  static uint32_t lastSensor = 0, lastLed = 0;
  const uint32_t now = millis();
  if (now - lastSensor >= kSensorPeriodMs) {
    lastSensor = now;
    dashboard::Values v{};
    logReadings(&v);
  }
  if (now - lastLed >= kLedPeriodMs) {
    lastLed = now;
    if (!leds::held()) leds::step();
  }
  dashboard::poll(collectForScreen);
  delay(10);
}
