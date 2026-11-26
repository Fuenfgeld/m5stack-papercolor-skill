// Wi-Fi station join (credentials from include/secrets.h) and mDNS.
#pragma once

#include <cstdint>

namespace wifi_link {

constexpr const char* kHostname = "papercolor";  // -> papercolor.local

// Blocks up to timeoutMs. Returns true when connected. Auto-reconnect stays on.
bool connect(uint32_t timeoutMs);

// Call from loop(). Returns true once each time the link (re)gains an IP.
bool pollConnected();

bool isConnected();
const char* ssid();
// Why the last attempt failed ("" if connected), e.g. "NO_AP_FOUND".
const char* failureReason();

}  // namespace wifi_link
