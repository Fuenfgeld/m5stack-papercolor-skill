# Buttons, LEDs, sensors, clock, battery

Working code for everything here: `assets/firmware/buttons-sensors`.

## Buttons

`M5.BtnA` (GPIO 10), `M5.BtnB` (GPIO 9), `M5.BtnC` (GPIO 1). Call `M5.update()` in the loop, then use `wasPressed()`, `wasReleased()`, `wasClicked()`, `wasHold()`, `wasDecideClickCount()`.

`M5.BtnPWR` is read through the power chip, not a GPIO, so expect click and hold events only. Its double click powers the board off and a long press was not tested.

`wasPressed()` fires on the press and `wasClicked()` only after release, so use `wasPressed()` for instant feedback. Buttons are sampled in `M5.update()`: a tap that falls entirely inside a blocking call, such as the 0.25 s of `display()`, can be missed.

Buttons keep working during a display refresh. Because any visible reaction costs 15 s, acknowledge a press with an LED or a sound first.

## RGB LEDs

Two WS2812-style LEDs on GPIO 21, driven through `M5.Led`. `M5.begin()` already switches their supply on.

```cpp
M5.Led.setAutoDisplay(false);
M5.Led.setBrightness(40);
M5.Led.setColor(0, 0xFF0000);   // LED 0 red
M5.Led.setColor(1, 0x0000FF);   // LED 1 blue
M5.Led.display();
```

`cfg.led_brightness` controls the power chip's system LED, not these.

## SHT40 temperature and humidity

M5Unified has no SHT4x driver. `sht40.cpp` is a small one on `M5.In_I2C`: command `0xFD`, wait 10 ms, read 6 bytes, check both CRCs.

The sensor is heated by the board. It read about 31 °C in an ordinary office, steady to ±0.03 °C. Treat it as board temperature unless you calibrate an offset; the offset was not measured.

## Real-time clock

RX8130CE, supported by M5Unified:

```cpp
auto now = M5.Rtc.getDateTime();
M5.Rtc.setDateTime(dt);          // rejects invalid dates
bool lost = M5.Rtc.getVoltLow(); // true after the clock lost power
```

- The clock arrived with a plausible time that was more than two minutes wrong. "Valid and no low-voltage flag" does not mean correct: set it from NTP or the host.
- Once set it matched the host to the second over 7 minutes and survived resets and reflashes.
- Keeping time through a full power-off was not tested.
- The example's `rtc_clock.cpp` falls back to the firmware build time when the clock is invalid, and `main.cpp` has a `settime` serial command.

## Battery

```cpp
int mv  = M5.Power.getBatteryVoltage();
int pct = M5.Power.getBatteryLevel();
```

- Readings jitter by about ±10 mV.
- On USB the voltage climbs as the battery charges, so the percentage is meaningless there.
- Charging state cannot be read on this board; `isCharging()` always returns 0. A rising voltage is the only sign.
- `M5.Power.getVBUSVoltage()` read about 4.9 V on USB, so it can tell USB power from battery. Its value on battery was not checked.
- Prefer M5Unified's power API. The standalone M5PM1 library rewrites the chip's I2C settings in `begin()`.

## Logging

Use one line per event in `key=value` form so scripts can parse it, and call `Serial.flush()` after lines a host waits for. See `gotchas.md` for why the serial log cannot be the only source of truth.
