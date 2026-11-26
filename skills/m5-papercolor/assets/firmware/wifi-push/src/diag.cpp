#include "diag.h"

#include <cstdarg>

namespace diag {
namespace {
char gLastError[96] = "";
}

void logf(const char* fmt, ...) {
  char buf[256];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(buf, sizeof(buf), fmt, ap);
  va_end(ap);
  Serial.printf("t=%lu %s\n", (unsigned long)millis(), buf);
}

void setLastError(const char* fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(gLastError, sizeof(gLastError), fmt, ap);
  va_end(ap);
  logf("event=error msg=\"%s\"", gLastError);
}

const char* lastError() { return gLastError; }

}  // namespace diag
