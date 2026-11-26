# Gotchas

Each of these cost real debugging time on the device.

## Display

- **Every draw call starts a 15 s refresh.** Auto display is on by default. Call `M5.Display.setAutoDisplay(false)` and `display()` once per page.
- **`M5.begin()` blocks for about 31 s** with the default config, because it clears the panel. Set `cfg.clear_display = false`.
- **Solid colours come out speckled.** The default mode dithers. Use `epd_fastest` and the exact palette RGB values.
- **`display()` returns before the panel is done.** Wait with `waitDisplay()` or poll `displayBusy()`.
- **A small update is not faster.** Area does not change the 15 s.

## Serial and flashing

- **The serial log loses lines.** Output written while no host has the port open is gone, and lines can arrive late or not at all even with the port open. To capture a boot log, open the port and reset from the same session (`serial_capture.py --reset`). For anything important, expose state another way, such as an HTTP status endpoint.
- **A reply can stick in the device** until the host writes again. Call `Serial.flush()` after lines a host waits for.
- **The board looks dead in download mode.** Holding the power button about 3 s enters it; the panel keeps its old image and nothing blinks. `esptool flash-id` still answers.
- **A reset does not leave that download mode.** Use `esptool --after watchdog-reset chip-id`. Download mode entered by `pio run -t upload` does not have this problem.
- **The serial port vanishes** when the chip sleeps or powers off, and comes back under the same name. Scripts must reopen it.
- **UART0 is not available.** GPIO 43 and 44 drive the display. Build with `ARDUINO_USB_CDC_ON_BOOT=1`.

## Network

- **A multipart upload crashes the stock handler.** In Arduino core 2.0.17, `WebServer::raw()` dereferences a null pointer when a raw-body handler receives a multipart file part. Check the content type first and answer 415.
- **`server.arg("plain")` truncates binary bodies** at the first zero byte, and black pixels are zeros. Use the raw-body callback.
- **A large upload makes the board deaf.** The core reads the whole declared body before the handler runs; 10 MB took 105 s. Refuse on `Content-Length` early and close the socket.
- **Uploads block the loop.** Poll time-critical work, such as starting the next refresh, from inside the body callback too.
- **One connection at a time.** A status request waits while an upload is in progress. Give polls a short timeout and retry.

## Sensors and power

- **The temperature reads several degrees high.** The board heats its own sensor.
- **The clock can be wrong without saying so.** Set it from the network.
- **Charging state is unreadable**, and the battery percentage means nothing on USB.
- **The codecs do not answer on I2C at boot.** They are unpowered until GPIO 45 is high.

## Audio

- **A short tone right after power-on is silent.** Wait 400 ms after starting the speaker.
- **Sounds lose their last 46 ms** if the speaker is stopped as soon as `isPlaying()` turns false.
- **Speaker and microphone cannot both run** through M5Unified. Stop one before starting the other.

## Host image conversion

- **Pastel and off-palette fills disappear or merge.** Without dithering, orange becomes red, purple becomes blue and light grey becomes white. Design with the six panel colours and act on `warning:` lines from `papercolor convert`.
- **Anti-aliased text turns to speckle** when dithered. Render text 1-bit.

## Working practice

- **The board is new.** Read the library sources under `.pio/libdeps/` before trusting an API from memory, and pin library commits.
- **Do not `pkill -f` a pattern** that also appears in your own command line; it kills your shell. Keep the PID.
- **Use `python -u`** when redirecting a capture script to a file, or a killed capture loses its buffered output.
- **One process per serial port.** A capture left running makes the next flash fail.
