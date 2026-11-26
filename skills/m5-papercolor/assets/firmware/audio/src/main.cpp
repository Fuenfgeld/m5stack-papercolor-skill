// audio: speaker (ES8311 + AW8737A) and MEMS mic (ES7210) through M5Unified.
// Standalone, no Wi-Fi. Speaker and mic are used one at a time (see audio.h).
//
// Buttons: A = 880 Hz tone, B = record 3 s then play it back, C = chime.
// Serial (USB CDC 115200), one command per line; every command ends with
//   t=<ms> evt=done cmd=<name> ok=0|1
//   help | status | idle
//   tone <hz> <ms> [volume 0-255]      sine tone (M5.Speaker.tone)
//   sound chime|beep                   built-in sound
//   vol <0-255>                        master volume (default 48)
//   mag <1-255>                        mic magnification (M5Unified default here: 16)
//   rate <4000-48000>                  mic sample rate for rec/loop (default 16000)
//   rec <seconds> [warmup_ms]          record, report evt=levels (peak/RMS/DC/clipped);
//                                      warmup_ms (default 150) is discarded after mic power-up
//   echo <hz> <ms>                     tone, then record 1 s straight away (no warm-up
//                                      discard) to see how fast the mic is live after the speaker
//   cycle <n> [vol]                    n x (100 ms 1 kHz beep -> rec 1 s) without idling between,
//                                      logs switch timings (speaker<->mic)
//   duplex <hz> <ms> [amp] [amp_on] [pre_ms]  full-duplex I2S self-test outside M5Unified: plays a
//                                      sine while recording (proves the speaker makes sound);
//                                      amp = DAC int16 peak (default 1000), amp_on 0 = amplifier
//                                      off (crosstalk control); result in evt=duplex_levels
//   mictask <dma_len> <dma_count> <prio>  M5Unified Mic DMA/task settings (128 8 2 by default)
//   mictone <hz> <amp> <s> [amp_on]    M5Unified mic records <s> while the speaker plays a sine
//                                      as I2S slave on the mic's clock (rate must be 16000)
//   hear tone <hz> <ms> [vol] | hear sound chime|beep | hear play
//                                      run that speaker action while the mic records it on the
//                                      speaker's clock (44.1 kHz) -> dump shows what came out
//   spkwarm <0|1|2> <ms>               after a cold codec power-up: 0 nothing, 1 wait, 2 play
//                                      silence for ms before the first sound
//   autoidle 0|1                       power codecs down after each command (default 1)
//   i2c                                power each codec via M5Unified, read chip IDs/registers
//   loop <seconds>                     record, report levels, play back
//   play                               play the last recording again
//   dump [first count]                 last recording as framed base64 WAV (wav_dump.h)
//   refresh                            draw the legend and start a ~15 s e-paper refresh
//                                      without blocking (try tone/rec while it runs)
#include <M5Unified.h>

#include <cstdlib>
#include <cstring>

#include "audio.h"
#include "duplex.h"
#include "kvlog.h"
#include "legend.h"
#include "wav_dump.h"

namespace {

uint32_t gMicRate = audio::kDefaultMicRate;
bool gAutoIdle = true;  // power the codecs down after every command / button action

// Runs a speaker action while the mic listens on the speaker's clock (duplex.h), so the
// recording shows what M5.Speaker really emitted. Result goes to the recording buffer.
// cut=true ends the speaker straight after the action (as idle() does) instead of
// listening 300 ms longer: shows whether the end of the sound survives Speaker.end().
bool hear(char* action, char* b1, char* b2, char* b3, bool cut) {
  constexpr uint32_t kRate = 44100, kMaxSeconds = 6;
  // Own capture buffer: "hear play" must not overwrite the recording it is about to play.
  static int16_t* buf = static_cast<int16_t*>(ps_malloc(kRate * kMaxSeconds * sizeof(int16_t)));
  const uint32_t t0 = millis();
  const bool fresh = !M5.Speaker.isRunning();
  if (!buf || !audio::prepareSpeaker() || !duplex::listenStart(buf, kRate * kMaxSeconds, kRate)) {
    duplex::listenStop();
    return false;
  }
  const uint32_t t1 = millis();
  bool ok = false;
  if (!strcmp(action, "tone") && b1 && b2) {
    ok = audio::tone(strtof(b1, nullptr), static_cast<uint32_t>(atoi(b2)), b3 ? atoi(b3) : -1);
  } else if (!strcmp(action, "sound") && b1) {
    ok = audio::playSound(b1);
  } else if (!strcmp(action, "play")) {
    ok = audio::playRecording();
  }
  if (cut) {
    audio::idle();  // Speaker.end() + codec power off; the capture stops with the clock
  } else {
    delay(300);  // keep listening for the decay
  }
  const size_t n = duplex::listenStop();
  int16_t* rec = audio::recordBuffer(n);  // publish the capture as the current recording
  if (rec) {
    memcpy(rec, buf, n * sizeof(int16_t));
    audio::setRecording(n, kRate);
  }
  kvlog("hear", "action=%s ok=%d speaker_fresh=%d setup_ms=%lu samples=%u", action, ok, fresh,
        (unsigned long)(t1 - t0), (unsigned)n);
  return ok && n > 0;
}

void logLevels(const audio::Levels& l) {
  kvlog("levels", "samples=%lu peak=%d peak_dbfs=%.1f rms=%.1f rms_dbfs=%.1f dc=%.1f clipped=%lu refreshing=%d",
        (unsigned long)l.samples, l.peak, l.peakDbfs, l.rms, l.rmsDbfs, l.dc, (unsigned long)l.clipped,
        legend::refreshing());
}

bool recordAndReport(uint32_t seconds, uint32_t warmupMs = audio::kWarmupMs) {
  audio::Levels l;
  kvlog("record_start", "seconds=%lu rate=%lu mag=%u", (unsigned long)seconds, (unsigned long)gMicRate,
        audio::micMagnification());
  const bool ok = audio::record(seconds, gMicRate, &l, warmupMs);
  if (ok) logLevels(l);
  return ok;
}

bool loopback(uint32_t seconds) {
  if (!recordAndReport(seconds)) return false;
  kvlog("playback_start", "volume=%u", audio::volume());
  return audio::playRecording();
}

bool cycle(long n, int vol) {
  bool ok = true;
  for (long i = 0; i < n && ok; ++i) {
    const uint32_t t0 = millis();
    ok = audio::tone(1000.0f, 100, vol) && recordAndReport(1);
    kvlog("cycle", "i=%ld ok=%d wall_ms=%lu", i, ok, (unsigned long)(millis() - t0));
  }
  return ok;
}

void status() {
  size_t n = 0;
  uint32_t rate = 0;
  audio::recording(&n, &rate);
  kvlog("status", "audio=%s volume=%u mic_rate=%lu mic_mag=%u rec_samples=%u rec_rate=%lu refreshing=%d "
        "batt_mv=%d psram_free=%lu", audio::stateName(), audio::volume(), (unsigned long)gMicRate,
        audio::micMagnification(), (unsigned)n, (unsigned long)rate, legend::refreshing(),
        (int)M5.Power.getBatteryVoltage(), (unsigned long)ESP.getFreePsram());
}

void help() {
  Serial.println("commands: help status idle i2c | tone <hz> <ms> [vol] | sound chime|beep | vol <0-255> | "
                 "mag <1-255> | rate <hz> | rec <s> [warmup_ms] | loop <s> | play | dump [first count] | "
                 "echo <hz> <ms> | cycle <n> [vol] | duplex <hz> <ms> [amp] [amp_on] [pre_ms] | "
                 "mictone <hz> <amp> <s> [amp_on] | hear|hearcut tone <hz> <ms> [vol]|sound <name>|play | "
                 "spkwarm <0-2> <ms> | autoidle 0|1 | mictask <len> <count> <prio> | refresh");
}

// Runs one command line; returns the command name for the evt=done line.
bool runCommand(char* line, const char** name) {
  char* save = nullptr;
  char* cmd = strtok_r(line, " ", &save);
  *name = cmd ? cmd : "";
  char* a1 = strtok_r(nullptr, " ", &save);
  char* a2 = strtok_r(nullptr, " ", &save);
  char* a3 = strtok_r(nullptr, " ", &save);
  char* a4 = strtok_r(nullptr, " ", &save);
  char* a5 = strtok_r(nullptr, " ", &save);
  if (!cmd) return false;
  const long n1 = a1 ? strtol(a1, nullptr, 10) : -1;
  const long n2 = a2 ? strtol(a2, nullptr, 10) : -1;
  bool ok = true;
  if (!strcmp(cmd, "help")) {
    help();
  } else if (!strcmp(cmd, "status")) {
    status();
  } else if (!strcmp(cmd, "idle")) {
    audio::idle();
  } else if (!strcmp(cmd, "tone")) {
    ok = a1 && a2 && audio::tone(strtof(a1, nullptr), static_cast<uint32_t>(n2), a3 ? atoi(a3) : -1);
  } else if (!strcmp(cmd, "sound")) {
    ok = a1 && audio::playSound(a1);
  } else if (!strcmp(cmd, "vol")) {
    ok = n1 >= 0 && n1 <= 255;
    if (ok) audio::setVolume(static_cast<uint8_t>(n1));
  } else if (!strcmp(cmd, "mag")) {
    ok = n1 >= 1 && n1 <= 255;
    if (ok) audio::setMicMagnification(static_cast<uint8_t>(n1));
  } else if (!strcmp(cmd, "rate")) {
    ok = n1 >= 4000 && n1 <= 48000;
    if (ok) gMicRate = static_cast<uint32_t>(n1);
  } else if (!strcmp(cmd, "rec")) {
    ok = n1 > 0 && recordAndReport(static_cast<uint32_t>(n1), n2 >= 0 ? static_cast<uint32_t>(n2) : audio::kWarmupMs);
  } else if (!strcmp(cmd, "echo")) {
    ok = a1 && a2 && audio::tone(strtof(a1, nullptr), static_cast<uint32_t>(n2), -1) && recordAndReport(1, 0);
  } else if (!strcmp(cmd, "cycle")) {
    ok = n1 > 0 && n1 <= 100 && cycle(n1, n2 >= 0 ? static_cast<int>(n2) : -1);
  } else if (!strcmp(cmd, "duplex")) {
    ok = a1 && a2 && duplex::run(strtof(a1, nullptr), static_cast<uint32_t>(n2), a3 ? atoi(a3) : 1000,
                                 a4 ? atoi(a4) != 0 : true, a5 ? static_cast<uint32_t>(atoi(a5)) : 500);
  } else if (!strcmp(cmd, "mictask")) {
    ok = n1 >= 16 && n1 <= 1024 && n2 >= 2 && n2 <= 32 && a3;
    if (ok) audio::setMicTask(static_cast<size_t>(n1), static_cast<size_t>(n2), static_cast<uint8_t>(atoi(a3)));
  } else if (!strcmp(cmd, "mictone")) {
    // M5Unified mic keeps running from the first (1 s) record; the slave tone then joins its clock.
    ok = a1 && a2 && n2 >= 0 && a3 && gMicRate == duplex::kRate && audio::record(1, gMicRate, nullptr) &&
         duplex::slaveToneStart(strtof(a1, nullptr), static_cast<int>(n2), a4 ? atoi(a4) != 0 : true);
    if (ok) {
      delay(300);
      ok = recordAndReport(static_cast<uint32_t>(atoi(a3)));
    }
    duplex::slaveToneStop();
  } else if (!strcmp(cmd, "hear")) {
    ok = a1 && hear(a1, a2, a3, a4, false);
  } else if (!strcmp(cmd, "hearcut")) {
    ok = a1 && hear(a1, a2, a3, a4, true);
  } else if (!strcmp(cmd, "spkwarm")) {
    ok = n1 >= 0 && n1 <= 2 && n2 >= 0 && n2 <= 3000;
    if (ok) audio::setSpeakerWarmup(static_cast<audio::WarmMode>(n1), static_cast<uint32_t>(n2));
  } else if (!strcmp(cmd, "autoidle")) {
    ok = n1 == 0 || n1 == 1;
    if (ok) gAutoIdle = n1 == 1;
  } else if (!strcmp(cmd, "i2c")) {
    audio::codecReport();
  } else if (!strcmp(cmd, "loop")) {
    ok = n1 > 0 && loopback(static_cast<uint32_t>(n1));
  } else if (!strcmp(cmd, "play")) {
    ok = audio::playRecording();
  } else if (!strcmp(cmd, "dump")) {
    size_t samples = 0;
    uint32_t rate = 0;
    const int16_t* data = audio::recording(&samples, &rate);
    ok = data != nullptr;
    if (ok) wav_dump::send(data, samples, rate, n1 > 0 ? n1 : 0, n2 > 0 ? n2 : 0);
  } else if (!strcmp(cmd, "refresh")) {
    legend::startRefresh();
  } else {
    ok = false;
    kvlog("serial_cmd", "error=unknown");
  }
  // Leave the codecs and amplifier unpowered between commands (saves power; the price is
  // the ~0.4 s codec warm-up before the next sound, see audio.cpp).
  if (gAutoIdle && strcmp(cmd, "dump") && strcmp(cmd, "status") && strcmp(cmd, "help")) audio::idle();
  return ok;
}

void pollSerial() {
  static char line[96];
  static size_t len = 0;
  while (Serial.available()) {
    const int c = Serial.read();
    if (c != '\n' && c != '\r') {
      if (len < sizeof(line) - 1) line[len++] = static_cast<char>(c);
      continue;
    }
    if (len == 0) continue;
    line[len] = '\0';
    len = 0;
    kvlog("serial_cmd", "text=\"%s\"", line);
    const char* name = "";
    const bool ok = runCommand(line, &name);
    kvlog("done", "cmd=%s ok=%d", name, ok);
    // The HW CDC driver can leave the tail of the TX ring buffer unsent until the host
    // writes again (seen here: evt=done held back for 90 s). flush() re-arms the TX
    // interrupt and waits (bounded by the TX timeout) until the buffer is empty.
    Serial.flush();
  }
}

void pollButtons() {
  if (M5.BtnA.wasClicked()) {
    kvlog("button", "btn=A action=tone");
    audio::tone(880.0f, 300, -1);
    audio::idle();
  }
  if (M5.BtnB.wasClicked()) {
    kvlog("button", "btn=B action=loopback seconds=3");
    audio::playSound("beep");  // cue: recording starts after this beep
    loopback(3);
    audio::idle();
  }
  if (M5.BtnC.wasClicked()) {
    kvlog("button", "btn=C action=chime");
    audio::playSound("chime");
    audio::idle();
  }
}

}  // namespace

void setup() {
  auto cfg = M5.config();
  cfg.serial_baudrate = 115200;
  cfg.clear_display = false;  // true blocks begin() for ~31 s
  M5.begin(cfg);
  const uint32_t w0 = millis();
  while (!Serial && millis() - w0 < 2000) delay(10);
  kvlog("boot", "firmware=papercolor-audio version=0.2.0 board=%d spk_enabled=%d mic_enabled=%d",
        static_cast<int>(M5.getBoard()), M5.Speaker.isEnabled(), M5.Mic.isEnabled());
  for (uint8_t addr : {static_cast<uint8_t>(0x18), static_cast<uint8_t>(0x40)}) {
    kvlog("i2c_probe", "addr=0x%02X present=%d note=codecs_answer_only_while_G45_high", addr, M5.In_I2C.scanID(addr));
  }
  legend::begin();
  audio::begin();
  status();
}

void loop() {
  M5.update();
  pollButtons();
  pollSerial();
  legend::poll();
  delay(5);
}
