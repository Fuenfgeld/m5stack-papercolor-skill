// Full-duplex acoustic self-test that bypasses M5Unified's Speaker/Mic classes.
//
// M5Unified runs the speaker on I2S0 and the mic on I2S1 with the same MCLK/BCLK/LRCK
// pins, so they can never run together. A single I2S port in TX+RX mode can drive the
// ES8311 (DOUT G38) and read the ES7210 (DIN G39) on one shared clock, which lets the
// mic hear the speaker. This module does exactly that, with the codec register sets
// copied from M5Unified (M5Unified.inl, board_M5PaperColor callbacks):
//   pre-roll silence -> sine burst -> silence, recorded at 16 kHz into the recording
//   buffer (so "dump" fetches it), with levels per phase logged.
// amp_on=0 keeps the AW8737A amplifier (G46) off while the DAC still plays: the
// difference between amp_on=1 and amp_on=0 separates sound from the speaker from
// electrical crosstalk inside the board.
#pragma once

#include <cstddef>
#include <cstdint>

namespace duplex {

constexpr uint32_t kRate = 16000;

// hz: tone frequency, ms: tone length (<= 2000), amplitude: int16 peak of the sine
// written to the DAC (the ES8311 adds its +8 dB DAC gain, as with M5Unified).
bool run(float hz, uint32_t ms, int amplitude, bool ampOn, uint32_t preMs = 500);

// Speaker as an I2S *slave* on I2S0, clocked by the BCLK/LRCK that M5Unified's running
// mic (I2S1, master) drives on G40/G41: plays a continuous sine from a background task
// while M5.Mic records. Only the clock pins' input paths are routed (the pins stay
// I2S1 outputs). Call with the M5Unified mic already running (codec power G45 high).
// Gives a sample-synchronous reference tone to check M5Unified's recordings for gaps.
bool slaveToneStart(float hz, int amplitude, bool ampOn = true);
void slaveToneStop();

// The reverse: the ES7210 is read on I2S1 as an I2S *slave* of the clock M5Unified's
// running speaker (I2S0, master) drives, so the mic records whatever M5.Speaker plays
// (tone, chime, playback) at the speaker rate. Call after M5.Speaker.begin() (G45 high).
// Captures up to maxSamples into buf from a background task; listenStop() returns the
// sample count.
bool listenStart(int16_t* buf, size_t maxSamples, uint32_t rate);
size_t listenStop();

}  // namespace duplex
