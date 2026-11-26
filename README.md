# M5Stack PaperColor skill for coding agents

An [Agent Skill](https://agentskills.io) that teaches a coding agent to use the **M5Stack PaperColor** (SKU C151): an ESP32-S3 board with a 4-inch **E Ink Spectra 6** six-colour e-paper display (400x600), battery, speaker, microphone and sensors.

It covers two jobs:

- **Show content:** render text, charts or photos for the six-colour panel and push them over Wi-Fi.
- **Write firmware:** program the board with PlatformIO, M5Unified and M5GFX.

It works with any agent that reads `SKILL.md` skills, such as Claude Code. Everything in it was measured on a real device, and it says where something was not.

## What the agent gets

- **Design rules for the panel:** minimum text size, which colours work for text, how to keep fills solid, which chart colours survive.
- **An image pipeline:** a Python tool that converts any image to the panel's six colours, with dithering for photos and exact colours for text and charts.
- **A network display firmware:** an HTTP endpoint that accepts an image and shows it about 21 seconds later.
- **Example firmware** for the display, buttons, RGB LEDs, SHT40, real-time clock, battery, speaker and microphone.
- **Hardware facts:** pin map, I2C addresses, power rails, tested PlatformIO settings.
- **Gotchas** that cost real debugging time, such as the 31-second start-up block, lost serial lines and the silent first tone.

## Install

```bash
git clone https://github.com/Fuenfgeld/m5stack-papercolor-skill
cp -r m5stack-papercolor-skill/skills/m5-papercolor ~/.claude/skills/     # Claude Code
```

For other agents, copy `skills/m5-papercolor/` to wherever your agent loads skills from, or tell it to read `skills/m5-papercolor/SKILL.md`.

Then ask for what you want, for example: *"Show today's calendar on my PaperColor"* or *"Write firmware that shows the temperature and beeps when I press a button."*

**Needs:** an M5Stack PaperColor on USB-C, [PlatformIO](https://platformio.org/install/cli) and [uv](https://docs.astral.sh/uv/). Developed on Linux.

## Quick start: push an image

```bash
cd skills/m5-papercolor/assets/firmware/wifi-push
cp include/secrets.h.example include/secrets.h      # add your Wi-Fi name and password
pio run -t upload

uv run --project ../../host papercolor card --title "Hello" --body "From my agent" -o out/hello
python3 push.py out/hello.bin --host papercolor.local
```

## Tested on real hardware

| Feature | Result |
|---|---|
| Six-colour display | Works. Every refresh takes about 15 s, whatever the area |
| Text and flat graphics | Crisp with exact palette colours and no dithering. 16 px is the practical minimum; yellow text is unreadable |
| Photos | Work with host-side dithering; recognisable but grainy |
| Wi-Fi image push | Works. About 21 s from upload to shown; 35 pushes in a row without a reset or memory leak |
| Buttons and RGB LEDs | Work |
| SHT40 | Works, but reads several degrees high because the board heats it |
| Real-time clock | Works once set; it arrived more than two minutes wrong |
| Battery voltage | Readable. Charging state is not |
| Speaker and microphone | Work at 8 to 48 kHz. Not at the same time through M5Unified |

Not tested yet: battery life and sleep modes (in progress), audio on battery, the access-token path of the push API, microSD, infrared, Grove port.

## Layout

```
skills/m5-papercolor/
├── SKILL.md       entry point: constraints, design rules, both workflows
├── references/    hardware, display, push API, peripherals, audio, gotchas
├── scripts/       serial capture and scripted serial sessions
└── assets/
    ├── host/      image pipeline (Python, uv)
    └── firmware/  display-test, wifi-push, buttons-sensors, audio
```

## Security

Wi-Fi credentials live in `include/secrets.h`, which is git-ignored. The push API has no authentication unless you set `API_TOKEN` there, and it uses plain HTTP: keep the board on a network you trust.

## Licence

MIT. Not affiliated with M5Stack or E Ink. Vendor documentation: [docs.m5stack.com](https://docs.m5stack.com/en/core/PaperColor).
