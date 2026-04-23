# Turn Any Broken DVD Player Into a Useful Display With ESP32

Portable DVD players often have one thing worth saving even after the optical drive dies: a surprisingly good LCD panel with a built-in composite AV decoder. This project keeps the original display path intact, injects composite video through the player's existing AV input, and uses an ESP32 to turn the screen into a self-contained dashboard.

The current firmware includes:

- A phone-friendly web UI remote
- A full-screen weather mode
- A crypto + S&P 500 mode
- A multi-lane world headlines mode
- A project showcase/spec-sheet mode
- LAN access over mDNS at `http://dvd.local`
- Setup over a temporary Wi-Fi hotspot on first boot

This repo is designed to be general. The tested example hardware is a Toshiba `SD-P1707SE`, but the same approach applies to other portable DVD players that have a working composite `AV IN` path.

Live weather mode on the DVD screen while probing the composite AV line on the bench:

![Oscilloscope demo with weather mode](docs/images/demo-oscilloscope-weather.jpg)

## Why This Approach Works

Instead of reverse-engineering the LCD ribbon, timing controller, or main video SoC, this project treats the DVD player like what it already is: a portable composite monitor.

That gives you a cleaner mod:

- Keep the original LCD, scaler, backlight, menu logic, and AV switching
- Inject video through the existing `AV IN`
- Avoid tapping the LCD directly
- Reuse the player's original 12 V power path and enclosure

If your DVD player can power on, switch to `AV IN`, and display an external composite source, this project is a good fit.

If it does **not** have composite `AV IN`, this repo is not a drop-in solution.

## Gallery

Final assembled example unit running the weather mode:

![Final weather display](docs/images/final-weather-display.jpg)

Reference hardware build using the Toshiba example unit with the case open during wiring:

![Internal layout](docs/images/project-overview.jpg)

Direct composite injection at the AV input section:

![AV input wiring](docs/images/av-input-wire.jpg)

Verified 5 V tap on the Toshiba example board (`5V1` pad, example only, always confirm with a meter on your own board):

![5V tap](docs/images/power-tap-5v1.jpg)

Mobile web remote, redacted for the public repo:

![Mobile web UI](docs/images/webui-mobile-redacted.jpg)

## Features

### Display Modes

| Mode | What it does |
| --- | --- |
| `Weather` | Full-screen dashboard for the configured location. The public demo build defaults to Bucharest, but the source is easy to retarget. |
| `Markets` | Large, readable composite-friendly view for `BTC`, `BCH`, `DGB`, plus an `S&P 500` panel. |
| `News` | Ten horizontally scrolling headline lanes tuned for low-resolution composite video. |
| `Showcase` | On-device project summary, wiring notes, and system status. |

### Web UI Remote

The ESP32 hosts a responsive control page that works well on a phone:

- Change display mode
- Save Wi-Fi credentials
- Refresh live data
- Soft-restart the ESP32
- Check uptime, heap, RSSI, and data freshness

After joining your LAN, the UI is available at:

- `http://dvd.local`

On first boot, or whenever no Wi-Fi is configured, the ESP32 starts its own setup hotspot.

## Tested Hardware

Tested reference build:

- Toshiba `SD-P1707SE` portable DVD player
- ESP32 dev board based on the original ESP32 with DAC output on `GPIO25`
- Composite AV input path selected from the player's original mode/menu logic

Expected to work on many other portable DVD players if they meet these conditions:

1. The display still powers on.
2. The player can switch to `AV IN`.
3. `AV IN` is analog composite video, not a digital-only path.
4. You can access `AV IN` video and ground internally or with a breakout.

Recommended ESP32 variants:

- Original ESP32 modules with DAC output such as `ESP32-WROOM` or `ESP32-WROVER`

Not recommended for this exact firmware path:

- `ESP32-C3`
- `ESP32-C6`
- `ESP32-S3`

Those boards do not match the same composite DAC workflow used here.

## Hardware Requirements

- Portable DVD player with working screen and composite `AV IN`
- ESP32 dev board with DAC output on `GPIO25`
- 12 V supply for the DVD player
- 12 V to 5 V buck converter for the ESP32, or a verified existing 5 V rail inside the player
- `150 ohm` resistor
- `100 ohm` resistor
- Hook-up wire
- Soldering tools
- Optional: `3.5 mm TRRS` breakout or AV jack breakout, depending on your player

## Wiring

### Generic Wiring

The published firmware outputs PAL color composite on `GPIO25` and expects the resistor divider below:

```text
ESP32 GPIO25 ---- 150 ohm ----+---- AV IN video
                              |
                            100 ohm
                              |
GND --------------------------+---- AV IN ground
```

Also connect:

- `ESP32 GND` to DVD player ground
- `ESP32 5V/VIN` to a 5 V source
- DVD player power exactly as required by the original hardware

### Recommended Power Topology

For the most portable and least board-specific build:

1. Keep the DVD player on its original power input.
2. Add a small buck converter from the player's input voltage to `5 V`.
3. Power the ESP32 from that buck converter.
4. Tie all grounds together.

### Toshiba Example Build

The Toshiba reference unit was wired like this:

- Video injected into the internal `AV IN` path
- Common ground tied between the ESP32 and player board
- ESP32 composite output on `GPIO25`
- Example `5 V` tap found on a pad labeled `5V1`

The Toshiba example is here to show one working implementation. Do **not** assume those exact pads exist on every player.

### System Diagram

```mermaid
flowchart LR
    PSU[DVD player power input] --> DVD[DVD player main board]
    PSU --> BUCK[12V to 5V buck]
    BUCK --> ESP[ESP32]

    ESP -->|GPIO25 composite| R1[150 ohm]
    R1 --> NODE[AV video node]
    NODE --> AV[DVD player AV IN]
    NODE --> R2[100 ohm to GND]

    ESP --- GND[Common ground]
    DVD --- GND
    BUCK --- GND
```

## Firmware Configuration

The demo build is intentionally easy to edit. The main public configuration lives near the top of [`src/main.cpp`](src/main.cpp):

- `kHostname`
- `kApSsid`
- `kApPass`
- `kWeatherLocationName`
- `kWeatherTimezoneParam`
- `kWeatherLatitude`
- `kWeatherLongitude`

Out of the box:

- No personal Wi-Fi credentials are hardcoded
- The device creates its own setup hotspot if no Wi-Fi is saved
- The example weather location is Bucharest

To change the weather location, edit those constants and rebuild.

## Flashing

### 1. Install PlatformIO

This project uses PlatformIO with Arduino for ESP32.

You can use:

- VS Code + PlatformIO IDE
- Or the PlatformIO CLI

### 2. Build

```bash
pio run
```

### 3. Upload

If your board auto-resets correctly:

```bash
pio run -t upload
```

If your board is picky about auto-reset, direct `esptool.py` flashing is often more reliable:

```bash
esptool.py \
  --chip esp32 \
  --port /dev/ttyUSB0 \
  --baud 57600 \
  --before default_reset \
  --after hard_reset \
  write_flash -z \
  0x1000 .pio/build/esp32dev/bootloader.bin \
  0x8000 .pio/build/esp32dev/partitions.bin \
  0xe000 <path-to-boot_app0.bin> \
  0x10000 .pio/build/esp32dev/firmware.bin
```

Find `boot_app0.bin` inside your local Arduino ESP32 framework package installed by PlatformIO.

Adjust the serial port if your ESP32 appears somewhere other than `/dev/ttyUSB0`.

The default board environment is defined in [`platformio.ini`](platformio.ini).

## First Boot and Wi-Fi Setup

Published builds start clean. No home SSID or password is embedded in the firmware.

On first boot:

1. Power the DVD player and the ESP32.
2. Switch the player to `AV IN`.
3. The ESP32 creates a setup hotspot:
   - SSID: `DVD-Display-Setup`
   - Password: `composite25`
4. Connect your phone or laptop to that hotspot.
5. Open:
   - `http://192.168.4.1`
6. Enter your home Wi-Fi credentials in the web UI.
7. Save the settings.
8. Once the ESP32 joins your LAN, open:
   - `http://dvd.local`

The device stores Wi-Fi credentials locally in ESP32 `Preferences` so it can reconnect after reboot.

## Security and Privacy

This repo has been cleaned for public release:

- No personal Wi-Fi SSID is hardcoded
- No personal Wi-Fi password is hardcoded
- The web UI does not echo back the saved Wi-Fi password
- The status API does not expose the saved SSID
- Public screenshots in `docs/images` were sanitized

What the firmware does store:

- Wi-Fi credentials in local ESP32 flash using `Preferences`
- The last selected display mode

That is normal for a self-contained embedded device. If you want to fully wipe the unit before sharing it, erase flash and re-upload the firmware.

## Composite Video Notes

This project intentionally goes through the player's AV decoder, not the LCD panel directly.

That means:

- You keep the original display electronics
- Timing is simpler than a raw LCD hack
- The image quality is limited by composite video

The firmware is tuned for:

- PAL color composite
- ESP32 DAC output on `GPIO25`
- The `150 ohm / 100 ohm` divider above

If you see a blue screen, rolling image, or black-and-white picture:

- Verify the player is really in `AV IN`
- Verify common ground
- Verify the resistor divider values
- Keep the video wire short
- Confirm you are hitting the actual composite video input, not audio or an alternate TRRS pin

## Troubleshooting

### I only get the player's blue "no signal" screen

- The player is not locking to composite sync.
- Check `GPIO25`.
- Check the resistor divider.
- Check that `AV IN` is selected.

### I get a picture but no color

- The decoder is seeing luma but not chroma.
- Recheck the divider and ground.
- Keep the video path short and clean.

### The image is unstable or framed poorly

- Some players are pickier than others.
- The active video area and porch timing may need small firmware adjustments for your decoder.
- Start with stable sync first, then tune framing.

### My player uses a 3.5 mm AV jack and I do not know the pinout

- Many portable DVD players use different TRRS pinouts.
- If possible, inject inside the player directly at the AV input video node instead of relying on an unknown cable pinout.

## Repo Layout

```text
.
├── docs/images/           README media
├── include/index_html.h   embedded web UI
├── scripts/patch_esp32lib.py
├── src/main.cpp           firmware, rendering, networking, data sources
└── platformio.ini         PlatformIO environment
```

## Data Sources

Current live data sources used by the firmware:

- Open-Meteo for weather
- Coinranking for crypto
- FRED and Yahoo fallback for S&P 500 data
- RSS-to-JSON feeds for news aggregation

If any upstream source changes format or rate limits aggressively, that mode may need an update.

## Open Source Notes

This project is intentionally documented as a reusable pattern:

- Use any AV-in capable portable DVD player as the display
- Keep the original LCD path intact
- Drive it with an ESP32 over composite
- Use the built-in web UI as the remote control surface

The Toshiba `SD-P1707SE` is the example build, not the only supported target.

## License

This project is released under the [MIT License](LICENSE).
