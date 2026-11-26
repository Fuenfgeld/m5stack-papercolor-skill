// Parse-friendly serial log: every line is "t=<millis> evt=<name> key=value ...".
// Values never contain spaces unless double-quoted.
#pragma once

#include <Arduino.h>

void kvlog(const char* evt, const char* fmt = nullptr, ...) __attribute__((format(printf, 2, 3)));
