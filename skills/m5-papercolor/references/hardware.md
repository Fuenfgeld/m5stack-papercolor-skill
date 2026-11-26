# Hardware

M5Stack PaperColor, SKU C151. Vendor page: <https://docs.m5stack.com/en/core/PaperColor>

| Part | Detail |
|---|---|
| SoC | ESP32-S3R8, 240 MHz dual core, 2.4 GHz Wi-Fi |
| Memory | 16 MB flash, 8 MB octal PSRAM |
| Display | 4" E Ink Spectra 6, ED2208-DOA (EL040EF1), 400x600 |
| Power chip | M5PM1, I2C 0x6E |
| Battery | 1250 mAh |
| Audio | ES8311 codec + AW8737A amplifier (speaker), ES7210 ADC (MEMS microphone) |
| Sensors | SHT40 temperature/humidity, RX8130CE real-time clock |
| Other | 3 user buttons, power button, 2 RGB LEDs, IR emitter, microSD slot, Grove port |

There is no touch screen.

## Pins

| Function | GPIO |
|---|---|
| E-paper SPI CLK / MOSI | 15 / 13 |
| E-paper CS / DC / BUSY / RST | 44 / 43 / 11 / 12 |
| microSD CS / MISO (shares CLK and MOSI) | 47 / 14 |
| I2C SDA / SCL | 3 / 2 |
| Button A / B / C | 10 / 9 / 1 |
| RGB LEDs (2, WS2812-style) | 21 |
| IR emitter | 48 |
| I2S MCLK / LRCK / BCLK | 42 / 41 / 40 |
| I2S speaker data out / microphone data in | 38 / 39 |
| Audio codec power enable | 45 |
| Speaker amplifier enable | 46 |
| RTC interrupt | 7 |
| Grove port (yellow / white) | 4 / 5 |

GPIO 43 and 44 are the default UART pins and are taken by the display. Logs go over USB CDC only.

## I2C devices

| Address | Device | Note |
|---|---|---|
| 0x6E | M5PM1 power chip | |
| 0x32 | RX8130CE RTC | |
| 0x44 | SHT40 | |
| 0x18 | ES8311 | Answers only while GPIO 45 is high |
| 0x40 | ES7210 | Answers only while GPIO 45 is high |

M5Unified opens the bus at 100 kHz; 400 kHz per transaction also works.

## Power rails

The M5PM1 switches the supplies. M5Unified and M5GFX turn on what they need during `M5.begin()`; no user code is required for the display, LEDs or microSD.

| M5PM1 output | Supplies |
|---|---|
| PYG0 | E-paper |
| PYG3 | microSD |
| LDO 3.3 V enable | RGB LEDs |
| Boost 5 V enable | Grove port output |

## PlatformIO settings

```ini
[env:m5stack-papercolor]
platform = espressif32 @ 6.12.0
board = esp32s3box
framework = arduino
board_build.partitions = default_16MB.csv
board_upload.flash_size = 16MB
board_upload.maximum_size = 16777216
board_build.arduino.memory_type = qio_opi
monitor_speed = 115200
build_flags =
  -DESP32S3
  -DBOARD_HAS_PSRAM
  -DCORE_DEBUG_LEVEL=3
  -DARDUINO_USB_CDC_ON_BOOT=1
  -DARDUINO_USB_MODE=1
lib_deps =
  M5Unified = https://github.com/m5stack/M5Unified#96576a14247ddc935149145aa6b51943464120f1
  M5GFX = https://github.com/m5stack/M5GFX#28d47949bdc84f30881623476f555398e2194313
```

The build reports about 6.5 MB of flash: that is the app partition of `default_16MB.csv`, not the chip size.

Tested with PlatformIO Core 6.2.0. `espressif32 @ 6.12.0` means Arduino core 2.0.17 on ESP-IDF 4.4, so I2S uses the legacy `driver/i2s.h` API. The pinned commits are M5Unified 0.3.0 and M5GFX 0.3.0. `M5.getBoard()` returns `board_M5PaperColor`.

## Power button

| Action | Effect |
|---|---|
| Single click | Power on or reset |
| Double click | Power off |
| Hold about 3 s with USB connected | ROM download mode (the board looks dead; this is normal) |

To leave a download mode entered with the button: `esptool --after watchdog-reset chip-id`. A normal reset returns to download mode.

## Before the first flash

Back up the factory firmware; it takes about 80 s:

```bash
uvx esptool --port /dev/ttyACM0 --baud 921600 read-flash 0 0x1000000 factory_16MB.bin
```
