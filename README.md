# ESPHome Sendspin clock

An ESP32 [Sendspin](https://www.sendspin-audio.com/) player (for example for
Music Assistant) with a Squeezebox-style OLED display, IR remote control, and
IR output that powers and controls an AV receiver.

- Plays Sendspin streams to an I2S DAC.
- 256x64 SSD1322 OLED. A full-height clock when idle, and a two-line
  now-playing screen with scrolling text while music plays, drawn with the
  original Squeezebox fonts.
- Works with the original Squeezebox remote: play, pause, next, previous,
  volume, mute and brightness (5 levels, 0 = off).
- IR output to a receiver's IR IN jack: discrete power on and off, volume, mute
  and an input selector. Codes are defaults in the YAML, editable in the web UI
  or Home Assistant, and can be learned from the receiver's own remote.
- A `Receiver Power` switch that Music Assistant can use as the player's power
  control through its Home Assistant plugin.

Built and tested with ESPHome 2026.11 on an ESP32-WROVER-E (8 MB flash, 8 MB
PSRAM) and a Marantz NR1403. Other receivers should work with their own codes.

## Hardware

| Part | Pins |
|---|---|
| I2S DAC (external) | BCK GPIO26, WS GPIO25, DATA GPIO27 |
| SSD1322 256x64 SPI OLED | CLK GPIO18, MOSI GPIO23, CS GPIO22, DC GPIO21, RESET GPIO19 |
| IR receiver (3-pin demodulating, e.g. TSOP) | OUT to GPIO34 (inverted) |
| IR out to the receiver's IR IN jack | 3.5 mm jack: tip to GPIO32, sleeve to GND |

The IR out pin drives the jack directly at the lowest drive strength (5 mA),
with no series resistor. That matched what a Squeezebox Classic's IR Blaster
output did with the same receiver. Check what your receiver's IR IN expects
before connecting anything. The pins are in `packages/sendspin-clock.yaml`.

## Setup

This repo is an ESPHome [package](https://esphome.io/components/packages/) plus
two [external components](https://esphome.io/components/external_components/).
You write a small device YAML that points at it, so nothing from the repo is
copied by hand and several projects can share one ESPHome config folder.

### 1. Generate the font header

The Squeezebox fonts are not included, because they belong to Slim Devices /
Lyrion and their license does not allow redistributing the graphics without
permission. Get `standard.1.font.bmp` and `standard.2.font.bmp` yourself (they
are in the `Graphics/` folder of a Lyrion Music Server install), check their
terms for your use, then run:

```
python3 tools/gen_font_header.py <folder with the two .bmp files> sb_font.h
```

Put the resulting `sb_font.h` next to your device YAML.

### 2. Secrets

Add these to your ESPHome `secrets.yaml` (see `secrets.yaml.example`):

- `wifi_ssid` and `wifi_password`, shared by all your devices.
- `sendspin_clock_api_key` and `sendspin_clock_fallback_password`, for this
  device only.

Each device needs its own API key and fallback password. The names are chosen in
the device YAML (`!secret ...`), so a second clock just uses another pair, such
as `sendspin_clock_2_api_key`. Generate a key with:

```
python3 -c "import os,base64;print(base64.b64encode(os.urandom(32)).decode())"
```

### 3. Device YAML

Copy `examples/sendspin-clock.yaml` into your ESPHome config folder, set the
timezone and any IR codes, and add it in the dashboard (or run
`esphome run sendspin-clock.yaml`). The folder should look like this:

```
config/
  secrets.yaml
  sb_font.h
  sendspin-clock.yaml      <- the device YAML
```

### Developing on a checkout

Copy `examples/sendspin-clock.yaml` to `dev.yaml` in the repo root (it is
gitignored) and replace its `packages:` and `external_components:` sections with
the local versions:

```yaml
packages:
  clock: !include packages/sendspin-clock.yaml

external_components:
  - source:
      type: local
      path: components
```

Put `secrets.yaml` and `sb_font.h` in the repo root too. Both are gitignored.
Then `esphome compile dev.yaml`.

## IR codes for the receiver

Each code is a line of text, with a default in the `ir_*` substitutions of the
package. Set a different default in your device YAML, or change it live in the
web UI or Home Assistant (the `IR Code ...` fields, saved on the device).

| Format | Example |
|---|---|
| `nec <address> <command>` | `nec 0x916E 0xDF20` |
| `rc5 <address> <command>` | `rc5 20 63` |
| `rc5x <system> <command> <extension>` | `rc5x 16 12 1` (Marantz extended RC-5) |
| `pronto <hex words>` | codes copied from sites like Remote Central |
| `raw <carrier_hz> <timings in us>` | `raw 38000 9000 -4500 560 ...` (marks +, spaces -) |

To learn a code from a remote, pick the slot in `IR Learn Target`, press
`IR Learn`, then press the button on the remote pointed at the clock within 15
seconds. `IR Status` shows the result. A wrongly typed code is reported there
too. Learned raw codes assume a 38 kHz carrier, because the receiver strips it.

IR is one-way, so `Receiver Power` and `Receiver Input` show the last command
sent, not the receiver's real state.

## Settings in the UI

Display brightness, clock size, vertical offset and dot gap, now-playing dot
gap, scroll speed, scroll frame rate (lower rates leave more main-loop time
for everything else) and 24-hour time. They are saved on the device.

## Repo layout

```
packages/sendspin-clock.yaml   the whole device config, as a package
components/sb_display/         header-only: Squeezebox text and clock drawing
components/ir_codes/           header-only: IR codes as text, send and learn
examples/sendspin-clock.yaml   the device YAML to copy
tools/gen_font_header.py       builds sb_font.h from the font bitmaps
```

## License

MIT, see `LICENSE`. That covers this repo only. The Squeezebox fonts, Squeezebox
and Slim Devices are trademarks or property of their respective owners and are
not included here.
