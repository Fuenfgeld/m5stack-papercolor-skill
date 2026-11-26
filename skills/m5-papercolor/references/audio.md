# Audio

Working code: `assets/firmware/audio`. M5Unified already configures both codecs and the power pins for this board, so no codec register code is needed.

| | Speaker | Microphone |
|---|---|---|
| Class | `M5.Speaker` | `M5.Mic` |
| I2S port | 0 | 1 |
| Default rate | 44.1 kHz stereo | 16 kHz mono |
| Chain | ES8311 → AW8737A → 1 W speaker | MEMS mic → ES7210 |

Both ports use the same clock pins, so one side must stop before the other starts:

```cpp
M5.Mic.end();
M5.Speaker.begin();
M5.Speaker.setVolume(255);          // 0..255
delay(400);                         // silent start, see below
M5.Speaker.tone(880, 300);          // returns at once
while (M5.Speaker.isPlaying()) delay(10);
delay(60);                          // let the last samples leave the buffer

M5.Speaker.end();                   // also cuts codec power (GPIO 45)
M5.Mic.begin();
M5.Mic.record(buffer, samples, 16000);
```

`M5.begin()` starts neither side. `tone()` and `record()` start their own side if needed. In a firmware that must stay responsive, replace the delays with a small state machine: warm up, play, wait out the tail, stop.

## What to get right

- **Silent start.** After codec power-on the speaker stays mute for about 0.3 s at 44.1 kHz. A short tone played at once is not heard at all. Wait 400 ms after `Speaker.begin()` when the codec was off.
- **Cut-off endings.** `isPlaying()` turns false about 46 ms before the sound has left the buffer. Wait that long before `Speaker.end()`.
- **Volume.** 48 of 255 is very quiet. 255 worked well for tones and for voice playback.
- **Switching cost.** Speaker to microphone takes about 56 ms plus a 150 ms warm-up to discard; the first 100 ms after microphone power-up contains a full-scale transient.
- **Microphone gain.** `magnification` 16 is the default and means a digital gain of 8. 1 is very quiet, 64 clips. Samples saturate at ±32751, not 32767.
- **Timing.** `record()` runs about 2 % longer than nominal at 16 kHz. No samples are lost, but do not use its wall time as a clock.
- **Sample rates.** 8, 11.025, 16, 22.05, 24, 32, 44.1 and 48 kHz all record correctly.

## Speaker and microphone together

M5Unified offers no full-duplex mode. It still works if one I2S port runs as a clock slave of the other, routing only the input signals so the clock pins keep being driven; `duplex.cpp` shows how. The speaker sits so close to the microphone that even quiet playback saturates it, so talking over playback is not practical.

## Moving recordings to a host

`host_audio.py` asks the firmware to record and receives the WAV as base64 lines with a CRC:

```bash
python3 host_audio.py /dev/ttyACM0 record 3 out.wav
```

A 3 s recording at 16 kHz transfers in about 0.7 s with no retransmits. It uses `termios`, so it runs on Linux and macOS only.

## Not tested

- Audio on battery, where the amplifier and a display refresh together could sag the supply.
- Loudness in dB and microphone self-noise.

A display refresh on USB power did not disturb playback or recording.
