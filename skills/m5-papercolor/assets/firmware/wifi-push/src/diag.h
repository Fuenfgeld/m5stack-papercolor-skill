// Serial logging in "key=value" style and a "last error" slot reported by GET /status.
#pragma once

#include <Arduino.h>

namespace diag {

// printf-style line prefixed with "t=<millis>".
void logf(const char* fmt, ...) __attribute__((format(printf, 1, 2)));

// Remembers a short error message (truncated to 95 chars) and logs it.
void setLastError(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
const char* lastError();

}  // namespace diag
