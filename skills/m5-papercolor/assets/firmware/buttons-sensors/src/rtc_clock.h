// RX8130CE RTC through M5Unified (M5.Rtc). M5Unified creates RX8130_Class for
// board_M5PaperColor (utility/RTC_Class.inl), so no custom driver is needed.
#pragma once

#include <M5Unified.h>

namespace clock_rtc {

// Logs RTC presence / low-voltage flag. If the RTC lost power or holds an invalid
// or pre-2025 date, sets it to the firmware build time (__DATE__ __TIME__, host local time).
void begin();

bool now(m5::rtc_datetime_t* out);

// "YYYY-MM-DD HH:MM:SS" -> RTC. Returns false on parse or I2C error.
bool setFromString(const char* text, const char* source);

// Formats as "YYYY-MM-DDTHH:MM:SS" (buf >= 20 bytes).
void format(const m5::rtc_datetime_t& dt, char* buf, size_t len);

}  // namespace clock_rtc
