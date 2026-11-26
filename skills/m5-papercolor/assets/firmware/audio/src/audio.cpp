#include "audio.h"

#include <M5Unified.h>

#include <cmath>
#include <cstring>

#include "kvlog.h"
#include "probe.h"

namespace audio {
namespace {

enum class State { Idle, Speaker, Mic };

constexpr gpio_num_t kCodecPowerPin = GPIO_NUM_45;  // ES8311 + ES7210 supply (AUDIO_PWR_EN)
constexpr gpio_num_t kAmpEnablePin = GPIO_NUM_46;   // AW8737A SPK_EN
constexpr uint32_t kChimeRate = 16000;
constexpr gpio_num_t kLrckPin = GPIO_NUM_41;  // shared I2S word clock (speaker and mic)
constexpr gpio_num_t kBclkPin = GPIO_NUM_40;
// M5Unified's mic path saturates at about +-32752 on this board (never 32767), so count
// anything this close to full scale as clipped.
constexpr int kClipLevel = 32700;

State gState = State::Idle;
uint8_t gVolume = kDefaultVolume;
int16_t* gRec = nullptr;
size_t gRecCap = 0, gRecLen = 0;
uint32_t gRecRate = 0;
int16_t* gChime = nullptr;
size_t gChimeLen = 0;
uint32_t gSpeakerEndMs = 0;  // millis() when the speaker last went quiet (0 = never)
// Measured on the device (hear tone ... after idle): the speaker path stays silent for
// roughly 300 ms after codec power (G45) comes up, so a 300 ms tone started straight
// after power-up produced no sound at all. By default the first sound after a cold
// power-up therefore waits until kSpeakerWarmMs have passed since G45 went high.
WarmMode gWarmMode = WarmMode::Delay;
uint32_t gWarmMs = kSpeakerWarmMs;
bool gCodecOn = false;     // G45 high (codec supply) as far as this module knows
uint32_t gCodecOnMs = 0;   // millis() when G45 last went high
int16_t gSilence[1600] = {};  // 100 ms at 16 kHz

// Logs the real I2S frame clock while a stream runs (see probe.h).
void logClock(const char* who, uint32_t nominal) {
  const float lrck = probe::pinHz(kLrckPin, 250);
  const float bclk = probe::pinHz(kBclkPin, 10);
  const float dout = probe::pinHz(GPIO_NUM_38, 10);  // speaker data line activity
  const float din = probe::pinHz(GPIO_NUM_39, 10);   // mic data line activity
  kvlog("i2s_clock", "who=%s nominal=%lu lrck_hz=%.1f bclk_hz=%.0f bclk_per_frame=%.1f dout_edges_hz=%.0f "
        "din_edges_hz=%.0f", who, (unsigned long)nominal, lrck, bclk, lrck > 0 ? bclk / lrck : 0.0f, dout, din);
}

// M5.Speaker.isPlaying() turns false once the last samples are queued for DMA, while
// dma_buf_count x dma_buf_len frames (8 x 256 at 44.1 kHz = 46 ms) still have to play.
// Measured: Speaker.end() straight after isPlaying()==false cut the last ~45 ms of a tone.
void waitPlayback(uint32_t timeoutMs) {
  const uint32_t t0 = millis();
  delay(5);
  while (M5.Speaker.isPlaying() && millis() - t0 < timeoutMs) delay(1);
  const auto& c = M5.Speaker.config();
  delay(c.dma_buf_len * c.dma_buf_count * 1000 / c.sample_rate + 5);
  gSpeakerEndMs = millis();
}

bool useSpeaker() {
  const uint32_t t0 = millis();
  const bool hadMic = M5.Mic.isRunning();
  if (hadMic) M5.Mic.end();
  const uint32_t t1 = millis();
  const bool fresh = !M5.Speaker.isRunning();
  if (fresh && !M5.Speaker.begin()) {
    kvlog("audio", "error=speaker_begin_failed");
    return false;
  }
  if (!gCodecOn) {  // Mic.end() leaves G45 high, so only a start from idle is a cold start
    gCodecOn = true;
    gCodecOnMs = t1;
  }
  M5.Speaker.setVolume(gVolume);
  gState = State::Speaker;
  uint32_t waited = 0;
  if (fresh && gWarmMode == WarmMode::Delay && millis() - gCodecOnMs < gWarmMs) {
    waited = gWarmMs - (millis() - gCodecOnMs);
    delay(waited);
  }
  if (fresh && gWarmMs && gWarmMode == WarmMode::Silence) {
    // Clocks run while something plays: feed silence so the codec/amp finish starting up.
    M5.Speaker.playRaw(gSilence, sizeof(gSilence) / 2, 16000, false, (gWarmMs + 99) / 100, -1, true);
    const uint32_t w0 = millis();
    delay(5);
    while (M5.Speaker.isPlaying() && millis() - w0 < gWarmMs + 500) delay(1);
  }
  if (fresh) {
    kvlog("switch", "to=speaker mic_end_ms=%lu spk_begin_ms=%lu from_mic=%d warm_wait_ms=%lu",
          (unsigned long)(t1 - t0), (unsigned long)(millis() - t1), hadMic, (unsigned long)waited);
  }
  return true;
}

// Returns true in *fresh when the mic (and codec power) had to be started.
bool useMic(bool* fresh) {
  const uint32_t t0 = millis();
  const bool hadSpeaker = M5.Speaker.isRunning();
  if (hadSpeaker) {
    waitPlayback(3000);
    M5.Speaker.end();  // also drives G45 low; Mic.begin() raises it again
  }
  const uint32_t t1 = millis();
  *fresh = !M5.Mic.isRunning();
  if (*fresh && !M5.Mic.begin()) {
    kvlog("audio", "error=mic_begin_failed");
    return false;
  }
  if (*fresh && (hadSpeaker || !gCodecOn)) {  // Speaker.end() dropped G45; Mic.begin() raised it
    gCodecOn = true;
    gCodecOnMs = t1;
  }
  gState = State::Mic;
  if (*fresh) {
    kvlog("switch", "to=mic spk_end_ms=%lu mic_begin_ms=%lu from_speaker=%d", (unsigned long)(t1 - t0),
          (unsigned long)(millis() - t1), hadSpeaker);
  }
  return true;
}

bool waitRecording(uint32_t timeoutMs) {
  const uint32_t t0 = millis();
  while (M5.Mic.isRecording()) {
    if (millis() - t0 > timeoutMs) return false;
    delay(5);
  }
  return true;
}

// Two decaying notes ("ding-dong", E5 then C5) generated once into PSRAM.
void buildChime() {
  const float notes[2] = {659.25f, 523.25f};
  const size_t perNote = kChimeRate * 35 / 100;  // 350 ms each
  gChimeLen = perNote * 2;
  gChime = static_cast<int16_t*>(ps_malloc(gChimeLen * sizeof(int16_t)));
  if (!gChime) return;
  for (size_t i = 0; i < gChimeLen; ++i) {
    const size_t k = i % perNote;
    const float t = static_cast<float>(k) / kChimeRate;
    const float f = notes[i / perNote];
    const float env = expf(-6.0f * t) * (k < 80 ? k / 80.0f : 1.0f);  // 5 ms attack, no click
    const float s = sinf(2 * PI * f * t) + 0.3f * sinf(4 * PI * f * t);
    gChime[i] = static_cast<int16_t>(12000.0f * env * s);
  }
}

}  // namespace

void begin() {
  auto mic = M5.Mic.config();
  mic.sample_rate = kDefaultMicRate;
  M5.Mic.config(mic);
  buildChime();
  idle();
  kvlog("audio_config", "spk_rate=%lu spk_stereo=%d spk_mag=%u spk_port=%d mic_rate=%lu mic_mag=%u mic_os=%u mic_port=%d "
        "mic_left=%d volume=%u",
        (unsigned long)M5.Speaker.config().sample_rate, M5.Speaker.config().stereo, M5.Speaker.config().magnification,
        (int)M5.Speaker.config().i2s_port, (unsigned long)M5.Mic.config().sample_rate, M5.Mic.config().magnification,
        M5.Mic.config().over_sampling, (int)M5.Mic.config().i2s_port, M5.Mic.config().left_channel, gVolume);
}

void setVolume(uint8_t v) {
  gVolume = v;
  M5.Speaker.setVolume(v);
}
uint8_t volume() { return gVolume; }

void setMicMagnification(uint8_t m) {
  if (M5.Mic.isRunning()) M5.Mic.end();
  auto cfg = M5.Mic.config();
  cfg.magnification = m;
  M5.Mic.config(cfg);
}
uint8_t micMagnification() { return M5.Mic.config().magnification; }

void setMicTask(size_t dmaLen, size_t dmaCount, uint8_t priority) {
  if (M5.Mic.isRunning()) M5.Mic.end();
  auto cfg = M5.Mic.config();
  cfg.dma_buf_len = dmaLen;
  cfg.dma_buf_count = dmaCount;
  cfg.task_priority = priority;
  M5.Mic.config(cfg);
  kvlog("mic_task", "dma_buf_len=%u dma_buf_count=%u task_priority=%u", (unsigned)cfg.dma_buf_len,
        (unsigned)cfg.dma_buf_count, cfg.task_priority);
}

bool tone(float hz, uint32_t ms, int vol) {
  if (hz < 20 || hz > 20000 || ms == 0 || ms > 10000 || !useSpeaker()) return false;
  if (vol >= 0) M5.Speaker.setVolume(static_cast<uint8_t>(vol > 255 ? 255 : vol));
  const uint32_t t0 = millis();
  const bool ok = M5.Speaker.tone(hz, ms);
  if (ok && ms >= 400) logClock("speaker", M5.Speaker.config().sample_rate);
  waitPlayback(ms + 1000);
  kvlog("tone_done", "ok=%d hz=%.0f ms=%lu wall_ms=%lu", ok, hz, (unsigned long)ms, (unsigned long)(millis() - t0));
  M5.Speaker.setVolume(gVolume);
  return ok;
}

bool playSound(const char* name) {
  if (strcmp(name, "beep") == 0) return tone(1000.0f, 150, -1);
  if (strcmp(name, "chime") != 0 || !gChime || !useSpeaker()) return false;
  const bool ok = M5.Speaker.playRaw(gChime, gChimeLen, kChimeRate, false, 1, -1, true);
  waitPlayback(3000);
  return ok;
}

bool record(uint32_t seconds, uint32_t rate, Levels* out, uint32_t warmupMs) {
  if (seconds < 1 || seconds > kMaxRecordSeconds || rate < 4000 || rate > 48000) return false;
  const size_t need = static_cast<size_t>(seconds) * rate;
  if (need > gRecCap) {
    free(gRec);
    gRec = static_cast<int16_t*>(ps_malloc(need * sizeof(int16_t)));
    gRecCap = gRec ? need : 0;
    gRecLen = 0;
    if (!gRec) return false;
  }
  bool fresh = false;
  if (!useMic(&fresh)) return false;
  if (fresh && warmupMs) {  // discard the power-up transient
    const size_t warm = rate * warmupMs / 1000;
    M5.Mic.record(gRec, warm, rate);
    waitRecording(warmupMs + 1000);
  }
  const uint32_t t0 = millis();
  if (!M5.Mic.record(gRec, need, rate)) return false;
  kvlog("record_capture", "since_speaker_end_ms=%ld warmup_ms=%lu",
        gSpeakerEndMs ? (long)(millis() - gSpeakerEndMs) : -1L,
        (unsigned long)(fresh ? warmupMs : 0));
  logClock("mic", rate);
  if (seconds >= 3) {  // the clock again near the end: does it drift once the task runs?
    while (millis() - t0 < seconds * 1000 - 600) delay(5);
    logClock("mic_late", rate);
  }
  const bool done = waitRecording(seconds * 1000 + 2000);
  gRecLen = done ? need : 0;
  gRecRate = rate;
  if (done && out) *out = measure(gRec, gRecLen);
  kvlog("record_done", "ok=%d seconds=%lu rate=%lu samples=%u wall_ms=%lu fresh_start=%d", done,
        (unsigned long)seconds, (unsigned long)rate, (unsigned)gRecLen, (unsigned long)(millis() - t0), fresh);
  return done;
}

bool playRecording() {
  if (!gRecLen || !useSpeaker()) return false;
  const bool ok = M5.Speaker.playRaw(gRec, gRecLen, gRecRate, false, 1, -1, true);
  waitPlayback(gRecLen * 1000 / gRecRate + 2000);
  return ok;
}

int16_t* recordBuffer(size_t samples) {
  if (samples > gRecCap) {
    free(gRec);
    gRec = static_cast<int16_t*>(ps_malloc(samples * sizeof(int16_t)));
    gRecCap = gRec ? samples : 0;
  }
  gRecLen = 0;
  return gRec;
}

void setRecording(size_t samples, uint32_t rate) {
  gRecLen = samples <= gRecCap ? samples : 0;
  gRecRate = rate;
}

void codecReport() {
  bool fresh = false;
  // ES8311 (0x18) is written by the speaker enable callback; chip ID 0xFD/0xFE = 0x83 0x11.
  if (useSpeaker()) {
    kvlog("codec", "chip=es8311 phase=speaker present=%d id=%02X%02X reg01=%02X reg02=%02X reg32=%02X "
          "es7210_present=%d", M5.In_I2C.scanID(0x18), M5.In_I2C.readRegister8(0x18, 0xFD, 100000),
          M5.In_I2C.readRegister8(0x18, 0xFE, 100000), M5.In_I2C.readRegister8(0x18, 0x01, 100000),
          M5.In_I2C.readRegister8(0x18, 0x02, 100000), M5.In_I2C.readRegister8(0x18, 0x32, 100000),
          M5.In_I2C.scanID(0x40));
  }
  // ES7210 (0x40) is written by the mic enable callback; chip ID 0x3D/0x3E = 0x72 0x10.
  if (useMic(&fresh)) {
    kvlog("codec", "chip=es7210 phase=mic present=%d id=%02X%02X reg11=%02X reg43_mic1_gain=%02X reg4B=%02X "
          "es8311_present=%d", M5.In_I2C.scanID(0x40), M5.In_I2C.readRegister8(0x40, 0x3D, 100000),
          M5.In_I2C.readRegister8(0x40, 0x3E, 100000), M5.In_I2C.readRegister8(0x40, 0x11, 100000),
          M5.In_I2C.readRegister8(0x40, 0x43, 100000), M5.In_I2C.readRegister8(0x40, 0x4B, 100000),
          M5.In_I2C.scanID(0x18));
  }
}

const int16_t* recording(size_t* samples, uint32_t* rate) {
  *samples = gRecLen;
  *rate = gRecRate;
  return gRecLen ? gRec : nullptr;
}

Levels measure(const int16_t* data, size_t n) {
  Levels l;
  l.samples = n;
  if (!n) return l;
  double sum = 0, sumSq = 0;
  for (size_t i = 0; i < n; ++i) {
    const int v = data[i];
    const int a = v < 0 ? -v : v;
    if (a > l.peak) l.peak = a;
    if (a >= kClipLevel) ++l.clipped;
    sum += v;
    sumSq += static_cast<double>(v) * v;
  }
  l.dc = static_cast<float>(sum / n);
  l.rms = static_cast<float>(sqrt(sumSq / n));
  l.rmsDbfs = l.rms > 0 ? 20.0f * log10f(l.rms / 32768.0f) : -120.0f;
  l.peakDbfs = l.peak > 0 ? 20.0f * log10f(l.peak / 32768.0f) : -120.0f;
  return l;
}

bool prepareSpeaker() { return useSpeaker(); }

void setSpeakerWarmup(WarmMode mode, uint32_t ms) {
  gWarmMode = mode;
  gWarmMs = ms;
}

void idle() {
  if (M5.Mic.isRunning()) M5.Mic.end();
  if (M5.Speaker.isRunning()) M5.Speaker.end();
  // Mic.end() leaves the codec supply on (its disable callback raises G45); switch it off.
  pinMode(kCodecPowerPin, OUTPUT);
  pinMode(kAmpEnablePin, OUTPUT);
  digitalWrite(kAmpEnablePin, LOW);
  digitalWrite(kCodecPowerPin, LOW);
  gCodecOn = false;
  gState = State::Idle;
}

const char* stateName() {
  switch (gState) {
    case State::Speaker: return "speaker";
    case State::Mic: return "mic";
    default: return "idle";
  }
}

}  // namespace audio
