# CLAUDE.md

E-Paper Dashboard: ESP32-S3 firmware (PlatformIO, Arduino) that shows Home Assistant on the RockBase NM-EPD-420's
4.2" e-paper screen. User guide: `README.md`, `docs/setup.md`.

## Privacy (this repository is public)

Never commit anything that identifies the owner, their family or their home, in files, commit messages, PR text or comments:
real names (use made-up ones: Morgan, Casey, Alex, Jordan, Sam), real towns, streets or addresses (use Lakeview, Hillcrest),
real coordinates, MAC addresses, VINs, **entity or device IDs and hostnames from the real Home Assistant**, Wi-Fi names,
email addresses, or credentials of any kind. A real dashboard file belongs on the device, never in the repository;
examples use made-up entity IDs (`examples/`).

- Commit as `Legal-Copy7045 <323378128+Legal-Copy7045@users.noreply.github.com>` (or the Claude no-reply address).
- The privacy guard (`.github/scripts/privacy_guard.py`) checks every pull request and push. If it fails, replace the value
  with a made-up one; never put the real value back to make it pass, and never print or copy the secret.

## Standard, checks and releases

- Follows the owner's project standard (`.github/standard.yaml`: version, `beyond:`, `exceptions:`).
- Before marking a PR ready: `pip install pyyaml platformio==6.2.0 && python3 regression/run.py check`.
  Every panel's build and the screen drawings: `python3 regression/run.py --stage device`.
- `VERSION` is the firmware version (read at build time); bump it with a `CHANGELOG.md` section in every PR to main.
  The merge releases it: CI builds every panel, attests, publishes the Release and the installer, and devices update.
- Layout changes: run `python3 firmware/tools/preview.py` and look at `firmware/.pio/preview/*.png` before pushing.

## Code map

- `firmware/lib/dashcore/` everything testable without the board (dashboard file, HA state, views, refresh rules);
  tests in `firmware/test/` (`pio test -e native`).
- `firmware/src/screens.cpp` the layout (any GFX surface); `display.cpp` the panel and its drawing task;
  `ha.cpp` websocket + REST; `portal.cpp` settings page; `net.cpp` Wi-Fi/hotspot; `updater.cpp` OTA; `board.h` pins.
