#include "wifi_link.h"

#include <ESPmDNS.h>
#include <WiFi.h>

#include <cstring>

#include "diag.h"
#include "secrets.h"

namespace wifi_link {
namespace {

constexpr uint32_t kRetryIntervalMs = 60000;
char gReason[64] = "not started";
volatile uint8_t gDisconnectReason = 0;
bool gWasConnected = false;
bool gMdnsStarted = false;

void onDisconnected(arduino_event_id_t, arduino_event_info_t info) {
  gDisconnectReason = info.wifi_sta_disconnected.reason;
}

bool placeholderCredentials() { return strcmp(WIFI_SSID, "YOUR_WIFI_SSID") == 0 || strlen(WIFI_SSID) == 0; }

void startMdns() {
  if (gMdnsStarted) return;
  gMdnsStarted = MDNS.begin(kHostname);
  if (gMdnsStarted) {
    MDNS.addService("http", "tcp", 80);
    diag::logf("event=mdns host=%s.local", kHostname);
  } else {
    diag::setLastError("mDNS start failed");
  }
}

void updateReason() {
  if (WiFi.status() == WL_CONNECTED) {
    gReason[0] = '\0';
  } else if (gDisconnectReason != 0) {
    snprintf(gReason, sizeof(gReason), "%s (%u)",
             WiFi.disconnectReasonName(static_cast<wifi_err_reason_t>(gDisconnectReason)), gDisconnectReason);
  } else {
    snprintf(gReason, sizeof(gReason), "timeout, status=%d", static_cast<int>(WiFi.status()));
  }
}

}  // namespace

bool connect(uint32_t timeoutMs) {
  if (placeholderCredentials()) {
    snprintf(gReason, sizeof(gReason), "edit include/secrets.h (placeholder SSID)");
    diag::setLastError("wifi not configured: %s", gReason);
    return false;
  }
  WiFi.onEvent(onDisconnected, ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
  WiFi.mode(WIFI_STA);
  WiFi.setHostname(kHostname);
  WiFi.setSleep(false);  // modem sleep adds 100+ ms latency per packet; costs battery
  WiFi.setAutoReconnect(true);
  const uint32_t t0 = millis();
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  diag::logf("event=wifi_connecting ssid=\"%s\"", WIFI_SSID);
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < timeoutMs) delay(100);
  updateReason();
  if (WiFi.status() != WL_CONNECTED) {
    diag::setLastError("wifi join failed: %s", gReason);
    return false;
  }
  gWasConnected = true;
  diag::logf("event=wifi_connected ssid=\"%s\" ip=%s rssi=%d join_ms=%lu", WIFI_SSID,
             WiFi.localIP().toString().c_str(), WiFi.RSSI(), (unsigned long)(millis() - t0));
  startMdns();
  return true;
}

bool pollConnected() {
  if (placeholderCredentials()) return false;
  const bool now = WiFi.status() == WL_CONNECTED;
  const bool gained = now && !gWasConnected;
  if (now != gWasConnected) {
    updateReason();
    diag::logf("event=wifi_%s ip=%s reason=\"%s\"", now ? "up" : "down", WiFi.localIP().toString().c_str(), gReason);
  }
  gWasConnected = now;
  if (gained) startMdns();
  // Safety net in case the core's auto-reconnect gave up (e.g. after a failed boot join).
  static uint32_t lastRetryMs = 0;
  if (!now && millis() - lastRetryMs > kRetryIntervalMs) {
    lastRetryMs = millis();
    WiFi.reconnect();
  }
  return gained;
}

bool isConnected() { return WiFi.status() == WL_CONNECTED; }
const char* ssid() { return WIFI_SSID; }
const char* failureReason() { return gReason; }

}  // namespace wifi_link
