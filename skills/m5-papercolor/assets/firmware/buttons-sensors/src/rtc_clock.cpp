#include "rtc_clock.h"

#include <cstdio>
#include <cstring>

#include "kvlog.h"

namespace clock_rtc {
namespace {

constexpr int kMinPlausibleYear = 2025;

// __DATE__ is "Mmm dd yyyy", __TIME__ is "hh:mm:ss".
bool buildTime(char* out, size_t len) {
  static const char* kMonths = "JanFebMarAprMayJunJulAugSepOctNovDec";
  char mon[4] = "";
  int day = 0, year = 0;
  if (sscanf(__DATE__, "%3s %d %d", mon, &day, &year) != 3) return false;
  const char* p = strstr(kMonths, mon);
  if (!p) return false;
  snprintf(out, len, "%04d-%02d-%02d %s", year, static_cast<int>((p - kMonths) / 3 + 1), day, __TIME__);
  return true;
}

}  // namespace

void format(const m5::rtc_datetime_t& dt, char* buf, size_t len) {
  snprintf(buf, len, "%04d-%02d-%02dT%02d:%02d:%02d", dt.date.year, dt.date.month, dt.date.date, dt.time.hours,
           dt.time.minutes, dt.time.seconds);
}

bool now(m5::rtc_datetime_t* out) { return M5.Rtc.isEnabled() && M5.Rtc.getDateTime(out) && out->isValid(); }

bool setFromString(const char* text, const char* source) {
  int y, mo, d, h, mi, s;
  if (sscanf(text, "%d-%d-%d %d:%d:%d", &y, &mo, &d, &h, &mi, &s) != 6) {
    kvlog("rtc_set", "ok=0 source=%s error=parse text=\"%s\"", source, text);
    return false;
  }
  const m5::rtc_date_t date(y, mo, d);  // weekDay -1: computed by M5Unified
  const m5::rtc_time_t time(h, mi, s);
  const bool ok = M5.Rtc.setDateTime(&date, &time);
  kvlog("rtc_set", "ok=%d source=%s value=%04d-%02d-%02dT%02d:%02d:%02d", ok, source, y, mo, d, h, mi, s);
  return ok;
}

void begin() {
  if (!M5.Rtc.isEnabled()) {
    kvlog("rtc", "enabled=0");
    return;
  }
  const bool voltLow = M5.Rtc.getVoltLow();
  m5::rtc_datetime_t dt;
  const bool valid = now(&dt);
  char text[24] = "invalid";
  if (valid) format(dt, text, sizeof(text));
  kvlog("rtc", "enabled=1 volt_low=%d valid=%d now=%s wd=%d", voltLow, valid, text, valid ? dt.date.weekDay : -1);
  if (voltLow || !valid || dt.date.year < kMinPlausibleYear) {
    char bt[24];
    if (buildTime(bt, sizeof(bt))) setFromString(bt, "build_time");
  }
}

}  // namespace clock_rtc
