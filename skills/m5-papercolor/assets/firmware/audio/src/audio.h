// Speaker / microphone through M5Unified, with the exclusive switching this board needs.
//
// What M5Unified does for board_M5PaperColor (M5Unified.inl):
//   Speaker: I2S0, MCLK G42, BCLK G40, LRCK G41, DOUT G38, 44.1 kHz stereo, magnification 1.
//            Enable callback drives G45 (codec power) + G46 (AW8737A enable) high and writes
//            the ES8311 init (MCLK taken from BCLK, DAC volume +16 dB). Disable drives both LOW.
//   Mic:     I2S1, same MCLK/BCLK/LRCK pins, DIN G39, left channel only, default 16 kHz,
//            over_sampling 1, magnification 16. Enable callback drives G45 high, waits
//            50 ms and writes the ES7210 init (MIC1 gain 0x1B); disable resets the ES7210.
// Consequences: speaker and mic share the I2S clock pins on two different I2S ports, so
// they cannot run at the same time; and Speaker.end() pulls G45 low, which also powers
// down the ES7210. Both start lazily (tone()/record() call begin() themselves), so every
// entry point here first stops the other side.
#pragma once

#include <cstddef>
#include <cstdint>

namespace audio {

constexpr uint8_t kDefaultVolume = 48;  // master volume 0..255 (M5Unified default 64)
constexpr uint32_t kDefaultMicRate = 16000;
constexpr uint32_t kMaxRecordSeconds = 20;

struct Levels {
  uint32_t samples = 0;
  int peak = 0;           // max |sample|
  float peakDbfs = -120;  // 20*log10(peak/32768)
  float rms = 0;
  float rmsDbfs = -120;
  float dc = 0;           // mean sample value
  uint32_t clipped = 0;   // |sample| >= 32767
};

void begin();

void setVolume(uint8_t v);
uint8_t volume();
// Mic magnification (M5Unified Mic config, default 16 on this board). Restarts the mic.
void setMicMagnification(uint8_t m);
uint8_t micMagnification();
// M5Unified Mic DMA/task settings (defaults 128 frames x 8 buffers, priority 2). Restarts the mic.
void setMicTask(size_t dmaLen, size_t dmaCount, uint8_t priority);

// Blocking playback helpers. volume < 0 keeps the current master volume.
bool tone(float hz, uint32_t ms, int volume);
bool playSound(const char* name);  // "chime" or "beep"

// Records `seconds` at `rate` into a PSRAM buffer (replaces the previous recording).
// warmupMs: on a fresh mic start, this much audio is recorded and thrown away first
// (0 keeps the power-up transient in the recording).
constexpr uint32_t kWarmupMs = 150;
bool record(uint32_t seconds, uint32_t rate, Levels* out, uint32_t warmupMs = kWarmupMs);
bool playRecording();
const int16_t* recording(size_t* samples, uint32_t* rate);

Levels measure(const int16_t* data, size_t n);

// For recordings made outside M5Unified (duplex.h): a PSRAM buffer of at least `samples`
// (nullptr on failure), then publish it so play/dump see it.
int16_t* recordBuffer(size_t samples);
void setRecording(size_t samples, uint32_t rate);

// Powers each codec through M5Unified and logs chip IDs and key registers read back over I2C.
void codecReport();

// What useSpeaker() does after powering the codec from cold, before the first sound:
// nothing, wait, or play silence (keeps the I2S clocks running) for `ms`.
// Default: Delay, i.e. wait until kSpeakerWarmMs after codec power-up (see audio.cpp).
enum class WarmMode : uint8_t { None = 0, Delay = 1, Silence = 2 };
constexpr uint32_t kSpeakerWarmMs = 400;
void setSpeakerWarmup(WarmMode mode, uint32_t ms);

// Starts M5Unified's speaker (codec power on) if it is not running yet.
bool prepareSpeaker();

// Stops speaker and mic and switches codec power (G45) and amplifier (G46) off.
void idle();
const char* stateName();  // "idle", "speaker", "mic"

}  // namespace audio
