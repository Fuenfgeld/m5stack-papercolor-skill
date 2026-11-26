// HTTP API on port 80 (Arduino core WebServer, synchronous, served from loop()).
//
//   POST /image   body = PC6F file (120012 bytes), any Content-Type except multipart/*.
//                 202 accepted (JSON with seq), 400 bad format, 401 bad token,
//                 411 empty body / no Content-Length, 413 too large (Content-Length > 2x file
//                 size is answered before the body is read and the socket is shut),
//                 415 multipart upload, 500 no receive buffer.
//   GET  /status  200 JSON (see http_api.cpp sendStatus()).
//   other         404 / 405, JSON {"ok":false,"error":...}
//
// Optional auth: if API_TOKEN is defined non-empty in secrets.h, POST /image
// requires header "X-PaperColor-Token". GET /status is always open.
#pragma once

namespace http_api {

constexpr const char* kFirmwareName = "papercolor-wifi-push";
constexpr const char* kFirmwareVersion = "0.1.2";

bool begin();   // allocates the PSRAM receive buffer and starts the server
void poll();    // call from loop()
bool anyImageAccepted();

}  // namespace http_api
