# E-Paper Dashboard

A Home Assistant dashboard for the **RockBase NM-EPD-420**: an ESP32-S3 board with a 4.2" e-paper screen, Wi-Fi
and a temperature and humidity sensor. It follows your Home Assistant entities live and redraws only when something
changes: alerts and appliances within about a minute, everything else every few minutes.

![The home page on the 4-colour screen (made-up readings)](docs/images/home-4c.png)

- **Home:** weather now and the forecast, rooms (temperature, humidity, CO2 with yellow and red levels), appliances
  (running with finish time and progress, or "Finished" in yellow), the car (battery, range, charging, notices).
- **Energy:** today's energy totals and the car's details.
- **Smoker:** pit temperature and probes against their targets, ready ones in yellow.
- **Alert bar:** red for alerts (doors, leaks, smoke, CO), yellow for warnings (detergent low, freezer door), or
  "All clear".

Buttons: **USER** next page, **hold USER** the setup screen (settings page address and PIN), **BOOT** refresh now.

## Screens

One build per panel; the installer offers all three. The panel is fixed at build time.

| Panel | Colours | Refresh |
|---|---|---|
| NM-EPD-420-4C (GDEY0420F51) | black, white, red, yellow | ~25-30 s |
| NM-EPD-420 (GDEY042Z98) | black, white, red | ~10 s |
| NM-EPD-420-BW (GYE042A87) | black and white | ~2-3 s |

A colour refresh takes a while and flashes: that's how these panels work. The dashboard waits at least 45 seconds
between refreshes (configurable) and draws in the background, so Home Assistant stays connected meanwhile.

## Install

1. Open the **[installer](https://legal-copy7045.github.io/E-reader/)** in Chrome or Edge, plug the board in by
   USB-C and install the build for your screen. Enter your Wi-Fi when asked.
2. Hold **USER** for two seconds: the screen shows the settings page's address and an 8-digit **PIN**.
3. On the settings page (user `admin`, the PIN): your Home Assistant address and a long-lived access token, then
   your dashboard file. Start from [`examples/dashboard.example.json`](examples/dashboard.example.json).

[`docs/setup.md`](docs/setup.md) covers the dashboard file, security and troubleshooting.

## Security and privacy

- The Home Assistant token is stored on the device only, sent only to your Home Assistant, and never shown again.
- The settings page needs the PIN from the device's screen and locks out devices that enter repeated wrong PINs,
  while a device that has already signed in keeps its access;
  the setup hotspot has its own 12-character password, also shown on the screen.
- Updates come only from this project's releases, for your panel, over verified HTTPS and checked by MD5; release
  builds carry GitHub build-provenance attestations.
- The device reads only the entities in your dashboard file. Your dashboard file stays on the device.

## Build it yourself

```bash
pip install platformio==6.2.0
cd firmware
pio run -e epd420-4c -t upload      # or epd420-3c / epd420-bw
pio test -e native                  # the dashboard logic's tests, no board needed
python3 tools/preview.py            # every screen as PNG images in firmware/.pio/preview/
```

Board pins come from RockBase's own [NM-EPD-420 repository](https://github.com/RockBase-lab/NM-EPD-420).

## Licence

[GPL-3.0](LICENSE), the licence of the GxEPD2 display library the firmware is built with.
