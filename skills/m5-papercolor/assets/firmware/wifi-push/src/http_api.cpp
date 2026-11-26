#include "http_api.h"

#include <M5Unified.h>
#include <WebServer.h>
#include <WiFi.h>
#include <lwip/sockets.h>

#include <cstring>

#include "diag.h"
#include "pc6f.h"
#include "screen.h"
#include "secrets.h"
#include "wifi_link.h"

namespace http_api {
namespace {

constexpr const char* kTokenHeader = "X-PaperColor-Token";
constexpr size_t kEarlyRejectBytes = 2 * pc6f::kFileSize;
#ifdef API_TOKEN
constexpr const char* kApiToken = API_TOKEN;
#else
constexpr const char* kApiToken = "";
#endif

WebServer gServer(80);

struct Upload {
  uint8_t* buf = nullptr;  // PSRAM, pc6f::kFileSize bytes
  size_t stored = 0;       // bytes copied into buf (capped at kFileSize)
  size_t received = 0;     // bytes seen on the wire
  bool started = false;
  bool rejectedEarly = false;  // 413 answered at RAW_START from Content-Length
  uint32_t startMs = 0;
};
Upload gUpload;
uint32_t gAcceptedSeq = 0;

bool authRequired() { return kApiToken[0] != '\0'; }

// Constant-time comparison so the token cannot be guessed by timing.
bool tokenMatches(const String& given) {
  const size_t n = strlen(kApiToken);
  uint8_t diff = given.length() == n ? 0 : 1;
  for (size_t i = 0; i < n; ++i) diff |= static_cast<uint8_t>(kApiToken[i] ^ (i < given.length() ? given[i] : 0));
  return diff == 0;
}

// Appends a JSON string literal with minimal escaping.
void appendJsonString(String& out, const char* s) {
  out += '"';
  for (; *s; ++s) {
    const char c = *s;
    if (c == '"' || c == '\\') {
      out += '\\';
      out += c;
    } else if (static_cast<uint8_t>(c) < 0x20) {
      out += ' ';
    } else {
      out += c;
    }
  }
  out += '"';
}

void sendError(int status, const char* reason) {
  String body = "{\"ok\":false,\"status\":";
  body += status;
  body += ",\"error\":";
  appendJsonString(body, reason);
  body += '}';
  gServer.send(status, "application/json", body);
  diag::setLastError("HTTP %d %s %s: %s", status, gServer.method() == HTTP_POST ? "POST" : "GET",
                     gServer.uri().c_str(), reason);
}

void onImageBody() {
  // The same callback is also used for multipart file parts (WebServer::upload()); then
  // raw() is a null unique_ptr and dereferencing it panics (LoadProhibited, seen on device).
  // Ignore those; onImage() answers 415.
  if (gServer.header("Content-Type").startsWith("multipart/")) return;
  // The server is synchronous: keep the refresh state machine running while a body arrives,
  // otherwise a finished refresh is noticed (and the next one started) only after the upload.
  screen::poll();
  HTTPRaw& raw = gServer.raw();
  switch (raw.status) {
    case RAW_START:
      gUpload.stored = gUpload.received = 0;
      gUpload.started = true;
      gUpload.rejectedEarly = false;
      gUpload.startMs = millis();
      // The core reads the whole declared body before calling onImage(); a 10 MB body kept the
      // device deaf for 105 s. For clearly wrong sizes answer 413 now and shut the socket so that
      // read loop ends (~5-10 s of read timeouts remain; a client still sending may see a reset
      // instead of the JSON). Near misses (<= 2x) are read fully and get the exact message.
      if (gServer.clientContentLength() > static_cast<int>(kEarlyRejectBytes)) {
        char msg[80];
        snprintf(msg, sizeof(msg), "Content-Length %d, expected %u", gServer.clientContentLength(),
                 (unsigned)pc6f::kFileSize);
        sendError(413, msg);
        gUpload.rejectedEarly = true;
        ::shutdown(gServer.client().fd(), SHUT_RDWR);  // client() is a copy: stop() would not close it
      }
      break;
    case RAW_WRITE: {
      gUpload.received += raw.currentSize;
      const size_t room = pc6f::kFileSize - gUpload.stored;
      const size_t n = raw.currentSize < room ? raw.currentSize : room;
      if (gUpload.buf && n) memcpy(gUpload.buf + gUpload.stored, raw.buf, n);
      gUpload.stored += n;
      break;
    }
    case RAW_ABORTED:  // the core closes the connection without calling the handler
      if (gUpload.rejectedEarly) {  // expected after the early 413; onImage() is not called
        gUpload.started = gUpload.rejectedEarly = false;
        break;
      }
      diag::setLastError("upload aborted after %u bytes (client stalled >5 s or disconnected)",
                         (unsigned)gUpload.received);
      gUpload.started = false;
      break;
    default:
      break;
  }
}

void onImage() {
  const bool started = gUpload.started;
  gUpload.started = false;
  const bool rejectedEarly = gUpload.rejectedEarly;
  gUpload.rejectedEarly = false;
  if (rejectedEarly) return;  // 413 already sent from onImageBody()
  if (authRequired() && !tokenMatches(gServer.header(kTokenHeader))) {
    return sendError(401, "missing or wrong X-PaperColor-Token header");
  }
  if (!started) {
    if (gServer.header("Content-Type").startsWith("multipart/")) {
      return sendError(415, "send the PC6F file as the raw body, not multipart form data");
    }
    return sendError(400, "no request body received");
  }
  if (!gUpload.buf) return sendError(500, "no PSRAM receive buffer");
  if (gUpload.received == 0) return sendError(411, "empty body; send Content-Length and the PC6F file");
  if (gUpload.received > pc6f::kFileSize) {
    char msg[80];
    snprintf(msg, sizeof(msg), "body %u bytes, expected %u", (unsigned)gUpload.received, (unsigned)pc6f::kFileSize);
    return sendError(413, msg);
  }
  char reason[96];
  const int status = pc6f::validate(gUpload.buf, gUpload.received, reason, sizeof(reason));
  if (status != 0) return sendError(status, reason);

  const uint32_t seq = ++gAcceptedSeq;
  const auto& st = screen::state();
  const bool behindRefresh = st.refreshing;
  const bool supersedes = st.pending && st.pendingSeq != 0;
  String body = "{\"ok\":true,\"seq\":";
  body += seq;
  body += ",\"bytes\":";
  body += gUpload.received;
  body += ",\"upload_ms\":";
  body += millis() - gUpload.startMs;
  body += ",\"queued_behind_refresh\":";
  body += behindRefresh ? "true" : "false";
  body += ",\"supersedes_seq\":";
  body += supersedes ? st.pendingSeq : 0;
  body += '}';
  gServer.send(202, "application/json", body);  // answer before decoding / refreshing
  diag::logf("event=image_accepted seq=%lu bytes=%u upload_ms=%lu behind_refresh=%d", (unsigned long)seq,
             (unsigned)gUpload.received, (unsigned long)(millis() - gUpload.startMs), behindRefresh);
  screen::drawImage(gUpload.buf, seq);
}

void addField(String& out, const char* key, long value) {
  out += ",\"";
  out += key;
  out += "\":";
  out += value;
}

void addField(String& out, const char* key, const char* value) {
  out += ",\"";
  out += key;
  out += "\":";
  appendJsonString(out, value);
}

void onStatus() {
  const auto& st = screen::state();
  String b = "{\"ok\":true";
  addField(b, "firmware", kFirmwareName);
  addField(b, "version", kFirmwareVersion);
  addField(b, "build", __DATE__ " " __TIME__);
  addField(b, "uptime_s", static_cast<long>(millis() / 1000));
  addField(b, "display_state", st.refreshing ? "refreshing" : "idle");
  b += ",\"pending\":";
  b += st.pending ? "true" : "false";
  addField(b, "accepted_seq", static_cast<long>(gAcceptedSeq));
  addField(b, "pending_seq", static_cast<long>(st.pending ? st.pendingSeq : 0));
  addField(b, "refreshing_seq", static_cast<long>(st.refreshing ? st.refreshingSeq : 0));
  addField(b, "shown_seq", static_cast<long>(st.shownSeq));
  addField(b, "images_shown", static_cast<long>(st.imagesShown));
  addField(b, "superseded", static_cast<long>(st.superseded));
  addField(b, "last_refresh_ms", static_cast<long>(st.lastRefreshMs));
  addField(b, "last_transfer_ms", static_cast<long>(st.lastTransferMs));
  addField(b, "last_decode_ms", static_cast<long>(st.lastDecodeMs));
  addField(b, "decode_mismatch_px", static_cast<long>(st.lastDecodeMismatch));
  addField(b, "epd_mode", static_cast<long>(M5.Display.getEpdMode()));
  addField(b, "last_error", diag::lastError());
  addField(b, "hostname", (String(wifi_link::kHostname) + ".local").c_str());
  addField(b, "ssid", wifi_link::ssid());
  addField(b, "ip", WiFi.localIP().toString().c_str());
  addField(b, "rssi_dbm", static_cast<long>(WiFi.RSSI()));
  addField(b, "free_heap", static_cast<long>(ESP.getFreeHeap()));
  addField(b, "free_psram", static_cast<long>(ESP.getFreePsram()));
  addField(b, "battery_mv", static_cast<long>(M5.Power.getBatteryVoltage()));
  addField(b, "battery_pct", static_cast<long>(M5.Power.getBatteryLevel()));
  b += ",\"auth_required\":";
  b += authRequired() ? "true" : "false";
  b += '}';
  gServer.send(200, "application/json", b);
}

}  // namespace

bool begin() {
  gUpload.buf = static_cast<uint8_t*>(heap_caps_malloc(pc6f::kFileSize, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (!gUpload.buf) diag::setLastError("PSRAM alloc of %u bytes failed", (unsigned)pc6f::kFileSize);
  static const char* headers[] = {kTokenHeader, "Content-Type"};
  gServer.collectHeaders(headers, 2);
  gServer.on("/image", HTTP_POST, onImage, onImageBody);
  gServer.on("/image", HTTP_GET, [] { sendError(405, "use POST /image"); });
  gServer.on("/status", HTTP_GET, onStatus);
  gServer.onNotFound([] { sendError(404, "unknown path; try GET /status or POST /image"); });
  gServer.begin();
  diag::logf("event=http_started port=80 auth_required=%d rx_buffer=%s", authRequired(),
             gUpload.buf ? "psram" : "none");
  return gUpload.buf != nullptr;
}

void poll() { gServer.handleClient(); }

bool anyImageAccepted() { return gAcceptedSeq > 0; }

}  // namespace http_api
