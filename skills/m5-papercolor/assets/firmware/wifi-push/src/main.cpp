// Wi-Fi image push.
// Joins Wi-Fi (include/secrets.h), announces papercolor.local over mDNS and serves
//   POST /image  (PC6F framebuffer, see pc6f.h)   GET /status  (JSON)
// The boot screen shows SSID / failure reason, IP and hostname. Uploads are answered
// as soon as they are validated; the ~15 s panel refresh runs afterwards from loop().
#include <M5Unified.h>
#include <WiFi.h>

#include "diag.h"
#include "http_api.h"
#include "screen.h"
#include "wifi_link.h"

namespace {

constexpr uint32_t kWifiJoinTimeoutMs = 20000;

void showConnectivityScreen() {
  char l0[64], l1[64], l2[64], l3[64], l4[64], l5[64];
  if (wifi_link::isConnected()) {
    snprintf(l0, sizeof(l0), "Wi-Fi: joined %s", wifi_link::ssid());
    snprintf(l1, sizeof(l1), "IP: %s", WiFi.localIP().toString().c_str());
  } else {
    snprintf(l0, sizeof(l0), "Wi-Fi FAILED (%s)", wifi_link::ssid());
    snprintf(l1, sizeof(l1), "%s", wifi_link::failureReason());
  }
  snprintf(l2, sizeof(l2), "Host: %s.local", wifi_link::kHostname);
  snprintf(l3, sizeof(l3), "POST /image  GET /status");
  snprintf(l4, sizeof(l4), "%s %s", http_api::kFirmwareName, http_api::kFirmwareVersion);
  snprintf(l5, sizeof(l5), "battery %d mV", (int)M5.Power.getBatteryVoltage());
  const char* lines[] = {l0, l1, l2, l3, l4, l5};
  screen::drawStatus(lines, 6);
  diag::logf("event=status_screen connected=%d line0=\"%s\" line1=\"%s\"", wifi_link::isConnected(), l0, l1);
}

}  // namespace

void setup() {
  auto cfg = M5.config();
  cfg.serial_baudrate = 115200;
  cfg.clear_display = false;  // true blocks begin() for ~31 s
  M5.begin(cfg);
  const uint32_t w0 = millis();
  while (!Serial && millis() - w0 < 2000) delay(10);
  diag::logf("event=boot firmware=%s version=%s psram_free=%lu", http_api::kFirmwareName,
             http_api::kFirmwareVersion, (unsigned long)ESP.getFreePsram());

  screen::begin();
  wifi_link::connect(kWifiJoinTimeoutMs);
  http_api::begin();  // also serves while Wi-Fi is still trying to reconnect
  showConnectivityScreen();
}

void loop() {
  http_api::poll();
  screen::poll();
  // A late join after a failed boot: show the new IP unless an image already took over.
  if (wifi_link::pollConnected() && !http_api::anyImageAccepted()) showConnectivityScreen();
  delay(2);
}
