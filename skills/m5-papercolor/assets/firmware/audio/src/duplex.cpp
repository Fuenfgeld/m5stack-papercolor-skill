#include "duplex.h"

#include <M5Unified.h>
#include <driver/i2s.h>

#include <esp_rom_gpio.h>
#include <soc/gpio_sig_map.h>
#include <soc/io_mux_reg.h>

#include <atomic>
#include <cmath>

#include "audio.h"
#include "kvlog.h"
#include "probe.h"

namespace duplex {
namespace {

constexpr i2s_port_t kPort = I2S_NUM_0;
constexpr gpio_num_t kCodecPowerPin = GPIO_NUM_45;
constexpr gpio_num_t kAmpEnablePin = GPIO_NUM_46;
constexpr uint8_t kEs8311 = 0x18, kEs7210 = 0x40;
constexpr size_t kBlock = 256;  // frames per i2s_write/i2s_read
constexpr uint32_t kPostMs = 700, kSettleMs = 250, kFadeMs = 5;

// Same register values M5Unified writes in _speaker_enabled_cb_papercolor.
constexpr uint8_t kEs8311Init[][2] = {
    {0x00, 0x80}, {0x01, 0xB5}, {0x02, 0x18}, {0x0D, 0x01},
    {0x12, 0x00}, {0x13, 0x10}, {0x32, 0xCF}, {0x37, 0x08},
};
// Same register values M5Unified writes in _microphone_enabled_cb_papercolor.
constexpr uint8_t kEs7210Init[][2] = {
    {0x00, 0xFF}, {0x00, 0x41}, {0x01, 0x1f}, {0x06, 0x00}, {0x07, 0x20}, {0x08, 0x10}, {0x09, 0x30},
    {0x0A, 0x30}, {0x20, 0x0a}, {0x21, 0x2a}, {0x22, 0x0a}, {0x23, 0x2a}, {0x02, 0xC1}, {0x04, 0x01},
    {0x05, 0x00}, {0x11, 0x60}, {0x40, 0x42}, {0x41, 0x70}, {0x42, 0x70}, {0x43, 0x1B}, {0x44, 0x00},
    {0x45, 0x00}, {0x46, 0x00}, {0x47, 0x00}, {0x48, 0x00}, {0x49, 0x00}, {0x4A, 0x00}, {0x4B, 0x00},
    {0x4C, 0xFF}, {0x01, 0x14},
};

// Per-phase statistics of the left (mic) and right slots plus the DFT bin at the tone.
struct Phase {
  double sumSqL = 0, sumSqR = 0, re = 0, im = 0;
  size_t n = 0;
  void add(int16_t l, int16_t r, float c, float s) {
    sumSqL += static_cast<double>(l) * l;
    sumSqR += static_cast<double>(r) * r;
    re += l * c;
    im -= l * s;
    ++n;
  }
  static float db(double v) { return v > 0 ? 20.0f * log10f(static_cast<float>(v) / 32768.0f) : -120.0f; }
  float rmsL() const { return n ? db(sqrt(sumSqL / n)) : -120; }
  float rmsR() const { return n ? db(sqrt(sumSqR / n)) : -120; }
  float toneDb() const { return n ? db(2.0 * sqrt(re * re + im * im) / n) : -120; }
};

bool writeRegs(uint8_t addr, const uint8_t (*regs)[2], size_t count) {
  bool ok = true;
  for (size_t i = 0; i < count; ++i) ok &= M5.In_I2C.writeRegister8(addr, regs[i][0], regs[i][1], 400000);
  return ok;
}

bool install() {
  i2s_config_t cfg = {};
  cfg.mode = static_cast<i2s_mode_t>(I2S_MODE_MASTER | I2S_MODE_TX | I2S_MODE_RX);
  cfg.sample_rate = kRate;
  cfg.bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT;
  cfg.channel_format = I2S_CHANNEL_FMT_RIGHT_LEFT;
  cfg.communication_format = I2S_COMM_FORMAT_STAND_I2S;
  cfg.dma_buf_count = 3;
  cfg.dma_buf_len = kBlock;
  cfg.use_apll = false;
  cfg.tx_desc_auto_clear = true;
  cfg.mclk_multiple = I2S_MCLK_MULTIPLE_256;
  cfg.bits_per_chan = I2S_BITS_PER_CHAN_16BIT;
  esp_err_t err = i2s_driver_install(kPort, &cfg, 0, nullptr);
  if (err != ESP_OK) {  // a leftover driver from M5Unified's speaker
    i2s_driver_uninstall(kPort);
    err = i2s_driver_install(kPort, &cfg, 0, nullptr);
  }
  if (err != ESP_OK) {
    kvlog("duplex", "error=i2s_install err=%d", err);
    return false;
  }
  i2s_pin_config_t pins = {};
  pins.mck_io_num = GPIO_NUM_42;
  pins.bck_io_num = GPIO_NUM_40;
  pins.ws_io_num = GPIO_NUM_41;
  pins.data_out_num = GPIO_NUM_38;
  pins.data_in_num = GPIO_NUM_39;
  err = i2s_set_pin(kPort, &pins);
  if (err != ESP_OK) {
    kvlog("duplex", "error=i2s_set_pin err=%d", err);
    i2s_driver_uninstall(kPort);
    return false;
  }
  i2s_zero_dma_buffer(kPort);
  return true;
}

}  // namespace

bool run(float hz, uint32_t ms, int amplitude, bool ampOn, uint32_t preMs) {
  if (hz < 50 || hz > 7000 || ms < 100 || ms > 2000 || amplitude < 0 || amplitude > 8000 || preMs < 300 ||
      preMs > 5000) {
    return false;
  }
  audio::idle();  // stops M5Unified's speaker and mic (uninstalls their I2S drivers)
  const size_t total = static_cast<size_t>(kRate) * (preMs + ms + kPostMs) / 1000;
  int16_t* rec = audio::recordBuffer(total);
  if (!rec || !install()) return false;

  pinMode(kCodecPowerPin, OUTPUT);
  pinMode(kAmpEnablePin, OUTPUT);
  digitalWrite(kCodecPowerPin, HIGH);
  digitalWrite(kAmpEnablePin, ampOn ? HIGH : LOW);
  delay(50);  // as M5Unified: codec supply settles before the register writes
  const bool i2cOk = writeRegs(kEs8311, kEs8311Init, sizeof(kEs8311Init) / 2) &&
                     writeRegs(kEs7210, kEs7210Init, sizeof(kEs7210Init) / 2);

  const size_t toneStart = kRate * preMs / 1000, toneLen = kRate * ms / 1000, fade = kRate * kFadeMs / 1000;
  const size_t settle = kRate * kSettleMs / 1000, tail = kRate * 100 / 1000;
  const float w = 2.0f * static_cast<float>(M_PI) * hz / kRate;
  Phase pre, during, post;
  int16_t tx[kBlock * 2], rx[kBlock * 2];
  size_t underruns = 0;
  int doutEdges = -1;  // rising edges on DOUT during the tone (0 = nothing reaches the codec)
  const uint32_t t0 = millis();
  for (size_t pos = 0; pos < total; pos += kBlock) {
    const size_t n = total - pos < kBlock ? total - pos : kBlock;
    for (size_t i = 0; i < n; ++i) {
      const size_t k = pos + i;
      float v = 0;
      if (k >= toneStart && k < toneStart + toneLen) {
        const size_t j = k - toneStart;
        float env = 1.0f;
        if (j < fade) env = static_cast<float>(j) / fade;
        if (toneLen - j < fade) env = static_cast<float>(toneLen - j) / fade;
        v = amplitude * env * sinf(w * j);
      }
      tx[2 * i] = tx[2 * i + 1] = static_cast<int16_t>(v);
    }
    if (pos <= toneStart + kRate / 10 && pos + n > toneStart + kRate / 10) probe::countStart(GPIO_NUM_38);
    if (pos <= toneStart + toneLen && pos + n > toneStart + toneLen) doutEdges = probe::countRead();
    size_t bytes = 0;
    i2s_write(kPort, tx, n * 4, &bytes, portMAX_DELAY);
    bytes = 0;
    i2s_read(kPort, rx, n * 4, &bytes, 1000);
    if (bytes < n * 4) ++underruns;
    for (size_t i = 0; i < n; ++i) {
      const size_t k = pos + i;
      const int16_t l = rx[2 * i], r = rx[2 * i + 1];
      rec[k] = l;
      const float c = cosf(w * k), s = sinf(w * k);
      if (k >= settle && k < toneStart) pre.add(l, r, c, s);
      if (k >= toneStart + tail && k < toneStart + toneLen) during.add(l, r, c, s);
      if (k >= toneStart + toneLen + tail && k < toneStart + toneLen + 4 * tail) post.add(l, r, c, s);
    }
  }
  const uint32_t wall = millis() - t0;
  const float lrck = probe::pinHz(GPIO_NUM_41, 250);

  digitalWrite(kAmpEnablePin, LOW);
  i2s_zero_dma_buffer(kPort);
  delay(20);
  i2s_driver_uninstall(kPort);
  digitalWrite(kCodecPowerPin, LOW);
  audio::setRecording(total, kRate);

  kvlog("duplex", "pre_ms=%lu hz=%.0f ms=%lu amplitude=%d amp_on=%d i2c_ok=%d samples=%u wall_ms=%lu lrck_hz=%.1f "
        "short_reads=%u tone_start_sample=%u dout_edges_in_tone=%d", (unsigned long)preMs, hz, (unsigned long)ms, amplitude, ampOn, i2cOk, (unsigned)total,
        (unsigned long)wall, lrck, (unsigned)underruns, (unsigned)toneStart, doutEdges);
  kvlog("duplex_levels", "pre_rms_l=%.1f pre_rms_r=%.1f pre_tone=%.1f tone_rms_l=%.1f tone_rms_r=%.1f "
        "tone_tone=%.1f post_rms_l=%.1f post_tone=%.1f snr_tone_db=%.1f",
        pre.rmsL(), pre.rmsR(), pre.toneDb(), during.rmsL(), during.rmsR(), during.toneDb(), post.rmsL(),
        post.toneDb(), during.toneDb() - pre.toneDb());
  return i2cOk && underruns == 0;
}

namespace {

std::atomic<bool> gSlaveRun{false};
TaskHandle_t gSlaveTask = nullptr;
float gSlaveHz = 1000;
int gSlaveAmp = 0;

void slaveTask(void*) {
  int16_t tx[kBlock * 2];
  // Assumes the mic runs at kRate (16 kHz): one LRCK frame per recorded sample.
  double phase = 0;
  const double step = 2.0 * M_PI * gSlaveHz / kRate;
  size_t frames = 0;
  while (gSlaveRun.load()) {
    for (size_t i = 0; i < kBlock; ++i) {
      const float env = frames < 160 ? frames / 160.0f : 1.0f;  // 10 ms fade-in
      tx[2 * i] = tx[2 * i + 1] = static_cast<int16_t>(gSlaveAmp * env * sin(phase));
      phase += step;
      if (phase > 2.0 * M_PI) phase -= 2.0 * M_PI;
      ++frames;
    }
    size_t bytes = 0;
    i2s_write(kPort, tx, sizeof(tx), &bytes, pdMS_TO_TICKS(100));
  }
  gSlaveTask = nullptr;
  vTaskDelete(nullptr);
}

}  // namespace

bool slaveToneStart(float hz, int amplitude, bool ampOn) {
  if (gSlaveRun.load() || hz < 50 || hz > 7000 || amplitude < 0 || amplitude > 8000) return false;
  i2s_config_t cfg = {};
  cfg.mode = static_cast<i2s_mode_t>(I2S_MODE_SLAVE | I2S_MODE_TX);
  cfg.sample_rate = kRate;
  cfg.bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT;
  cfg.channel_format = I2S_CHANNEL_FMT_RIGHT_LEFT;
  cfg.communication_format = I2S_COMM_FORMAT_STAND_I2S;
  cfg.dma_buf_count = 4;
  cfg.dma_buf_len = kBlock;
  cfg.tx_desc_auto_clear = true;
  cfg.bits_per_chan = I2S_BITS_PER_CHAN_16BIT;
  esp_err_t err = i2s_driver_install(kPort, &cfg, 0, nullptr);
  if (err != ESP_OK) {
    i2s_driver_uninstall(kPort);
    err = i2s_driver_install(kPort, &cfg, 0, nullptr);
  }
  if (err != ESP_OK) {
    kvlog("slave_tone", "error=i2s_install err=%d", err);
    return false;
  }
  i2s_pin_config_t pins = {};
  pins.mck_io_num = I2S_PIN_NO_CHANGE;
  pins.bck_io_num = I2S_PIN_NO_CHANGE;  // routed by hand: i2s_set_pin would make them inputs
  pins.ws_io_num = I2S_PIN_NO_CHANGE;
  pins.data_out_num = GPIO_NUM_38;
  pins.data_in_num = I2S_PIN_NO_CHANGE;
  i2s_set_pin(kPort, &pins);
  PIN_INPUT_ENABLE(GPIO_PIN_MUX_REG[GPIO_NUM_40]);
  PIN_INPUT_ENABLE(GPIO_PIN_MUX_REG[GPIO_NUM_41]);
  esp_rom_gpio_connect_in_signal(GPIO_NUM_40, I2S0O_BCK_IN_IDX, false);
  esp_rom_gpio_connect_in_signal(GPIO_NUM_41, I2S0O_WS_IN_IDX, false);
  i2s_zero_dma_buffer(kPort);

  pinMode(kAmpEnablePin, OUTPUT);
  digitalWrite(kAmpEnablePin, ampOn ? HIGH : LOW);
  const bool i2cOk = writeRegs(kEs8311, kEs8311Init, sizeof(kEs8311Init) / 2);
  gSlaveHz = hz;
  gSlaveAmp = amplitude;
  gSlaveRun.store(true);
  xTaskCreatePinnedToCore(slaveTask, "slave_tone", 4096, nullptr, 3, &gSlaveTask, 1);
  kvlog("slave_tone", "start hz=%.0f amplitude=%d amp_on=%d i2c_ok=%d", hz, amplitude, ampOn, i2cOk);
  return i2cOk;
}

void slaveToneStop() {
  if (!gSlaveRun.load()) return;
  gSlaveRun.store(false);
  for (int i = 0; i < 50 && gSlaveTask; ++i) delay(5);
  digitalWrite(kAmpEnablePin, LOW);
  i2s_driver_uninstall(kPort);
  kvlog("slave_tone", "stop");
}

namespace {

std::atomic<bool> gListenRun{false};
std::atomic<size_t> gListenLen{0};
TaskHandle_t gListenTask = nullptr;
int16_t* gListenBuf = nullptr;
size_t gListenMax = 0;
constexpr i2s_port_t kListenPort = I2S_NUM_1;

void listenTask(void*) {
  int16_t rx[kBlock * 2];
  while (gListenRun.load()) {
    size_t bytes = 0;
    i2s_read(kListenPort, rx, sizeof(rx), &bytes, pdMS_TO_TICKS(50));
    size_t len = gListenLen.load();
    for (size_t i = 0; i + 1 < bytes / 2 && len < gListenMax; i += 2) gListenBuf[len++] = rx[i];  // left = MIC1
    gListenLen.store(len);
  }
  gListenTask = nullptr;
  vTaskDelete(nullptr);
}

}  // namespace

bool listenStart(int16_t* buf, size_t maxSamples, uint32_t rate) {
  if (gListenRun.load() || !buf || !maxSamples) return false;
  i2s_config_t cfg = {};
  cfg.mode = static_cast<i2s_mode_t>(I2S_MODE_SLAVE | I2S_MODE_RX);
  cfg.sample_rate = rate;
  cfg.bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT;
  cfg.channel_format = I2S_CHANNEL_FMT_RIGHT_LEFT;
  cfg.communication_format = I2S_COMM_FORMAT_STAND_I2S;
  cfg.dma_buf_count = 8;
  cfg.dma_buf_len = kBlock;
  cfg.bits_per_chan = I2S_BITS_PER_CHAN_16BIT;
  esp_err_t err = i2s_driver_install(kListenPort, &cfg, 0, nullptr);
  if (err != ESP_OK) {
    i2s_driver_uninstall(kListenPort);
    err = i2s_driver_install(kListenPort, &cfg, 0, nullptr);
  }
  if (err != ESP_OK) {
    kvlog("listen", "error=i2s_install err=%d", err);
    return false;
  }
  i2s_pin_config_t pins = {};
  pins.mck_io_num = I2S_PIN_NO_CHANGE;
  pins.bck_io_num = I2S_PIN_NO_CHANGE;  // routed by hand: the pins stay outputs of I2S0
  pins.ws_io_num = I2S_PIN_NO_CHANGE;
  pins.data_out_num = I2S_PIN_NO_CHANGE;
  pins.data_in_num = GPIO_NUM_39;
  i2s_set_pin(kListenPort, &pins);
  PIN_INPUT_ENABLE(GPIO_PIN_MUX_REG[GPIO_NUM_40]);
  PIN_INPUT_ENABLE(GPIO_PIN_MUX_REG[GPIO_NUM_41]);
  esp_rom_gpio_connect_in_signal(GPIO_NUM_40, I2S1I_BCK_IN_IDX, false);
  esp_rom_gpio_connect_in_signal(GPIO_NUM_41, I2S1I_WS_IN_IDX, false);
  const bool i2cOk = writeRegs(kEs7210, kEs7210Init, sizeof(kEs7210Init) / 2);
  gListenBuf = buf;
  gListenMax = maxSamples;
  gListenLen.store(0);
  gListenRun.store(true);
  xTaskCreatePinnedToCore(listenTask, "listen", 4096, nullptr, 3, &gListenTask, 1);
  kvlog("listen", "start rate=%lu max_samples=%u i2c_ok=%d", (unsigned long)rate, (unsigned)maxSamples, i2cOk);
  return i2cOk;
}

size_t listenStop() {
  if (!gListenRun.load()) return 0;
  gListenRun.store(false);
  for (int i = 0; i < 50 && gListenTask; ++i) delay(5);
  i2s_driver_uninstall(kListenPort);
  const size_t n = gListenLen.load();
  kvlog("listen", "stop samples=%u", (unsigned)n);
  return n;
}

}  // namespace duplex
