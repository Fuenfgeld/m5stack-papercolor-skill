#include "kvlog.h"

#include <cstdarg>

void kvlog(const char* evt, const char* fmt, ...) {
  char buf[224] = "";
  if (fmt) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
  }
  Serial.printf("t=%lu evt=%s%s%s\n", (unsigned long)millis(), evt, buf[0] ? " " : "", buf);
}
