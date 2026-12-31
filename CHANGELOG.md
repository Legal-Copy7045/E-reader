# Changelog

All notable changes, newest first ([Keep a Changelog](https://keepachangelog.com/en/1.1.0/), [SemVer](https://semver.org/)).
Merging a version bump to `main` releases it.

## [0.1.8] - 2026-12-31

### Changed
- The refresh period can now be set on the device's settings page (**Refresh every**, 1 to 240 minutes), without a
  rebuild or a dashboard file edit. It is stored on the device with the other settings and overrides
  `refresh_minutes` in the dashboard file.

## [0.1.7] - 2026-12-31

### Changed
- The header now says "Refreshed: " before the date and time, so the time is not cut off at the right edge.

## [0.1.6] - 2026-12-31

### Changed
- The default refresh is now every 30 minutes (was 5 minutes). A dashboard file with its own `refresh_minutes`
  setting keeps that value.
- The header now says "Last refreshed: " before the date and time. When the "update" or "offline" mark is also in
  the header, the text is cut with "..." to fit.

## [0.1.5] - 2026-12-29

### Fixed
- The clock in the header stayed at the time of the last change for up to an hour, so the screen looked stuck. The
  clock is now part of what decides a redraw, so it updates every `refresh_minutes` (default 5 minutes), or every hour
  at most when `refresh_minutes` is higher.
- A short press of USER did nothing when the dashboard file had only one page. It now refreshes the screen in that
  case (with more pages, it still shows the next page). The board also writes a button press to the serial log.
- The screen could keep the first picture after a restart: each picture put the panel into deep sleep and the next
  picture did not wake it, so every later refresh finished in about 0.2 s without the panel becoming busy. The panel
  is now reset and started again before every picture and is not put into deep sleep between pictures.

## [0.1.4] - 2026-12-29

### Fixed
- Saving settings or the dashboard file blanked the screen with "--" until the next refresh: it reconnected and
  cleared Home Assistant's state even when the address and token did not change, then drew an empty dashboard. It
  now keeps the connection and its state, and waits for Home Assistant before the first picture instead of drawing
  it empty.
- The buttons now use the chip's internal pull-ups as well, so a short press of USER is seen reliably.

## [0.1.3] - 2026-12-29

### Fixed
- Saving the dashboard file failed with "Couldn't write the file" because the file system looked for a partition
  labelled `spiffs`, while the partition table names it `littlefs`. It now mounts the right partition.

## [0.1.2] - 2026-12-27

### Changed
- Updates and the installer have their own address, `ereader.suspicious-goose.com`. The files are the same ones as
  before; the old address keeps working for boards that haven't updated yet.

## [0.1.1] - 2026-12-18

### Security
- Wrong PINs on the settings page: a browser that has entered the right PIN is remembered (a cookie, kept across
  restarts) and is never held back, so someone else's guessing can't keep the owner out. Everyone else shares 30
  wrong PINs refilled at one every 10 seconds, so switching network addresses buys no extra guesses. Holding USER
  shows a one-time sign-in address on the screen that lets a new browser in for 3 minutes, even while someone is
  guessing.
- The installer page names the hotspot key; a failed dashboard save keeps the old file; an old Home Assistant error
  no longer shows while signing in again.
- The setup hotspot has its own random 12-character password (the "hotspot key" on the setup screen) instead of the
  8-digit PIN, which was short enough to crack from a captured handshake. Existing boards make one on first start.

## [0.1.0] - 2026-12-18

### Added
- E-Paper Dashboard firmware for the RockBase NM-EPD-420 (ESP32-S3, 4.2" e-paper): a Home Assistant dashboard with
  weather and forecast, rooms (temperature, humidity, CO2), appliances (running, finish time, progress, just
  finished), the car (battery, range, charging, notices), energy, and a smoker page; a red and yellow alert bar for
  doors, leaks, smoke and other conditions.
- One build per panel: 4-colour (black, white, red, yellow), 3-colour (black, white, red) and black and white.
- Live updates over Home Assistant's websocket API for just the dashboard's entities; urgent changes (alerts,
  appliances starting or finishing) reach the screen within a minute, others at most every few minutes.
- The dashboard file (`examples/dashboard.example.json`), checked before it is saved on the device.
- Settings page on the device behind an 8-digit PIN shown on its screen, with a lockout after wrong PINs; setup
  hotspot when there is no Wi-Fi; Wi-Fi from the browser installer (Improv).
- The board's own temperature, humidity and battery published to Home Assistant.
- Over-the-air updates from released firmware only, for the device's own panel, checked by MD5 over verified HTTPS.
- Browser installer on GitHub Pages and attested release builds.
- The project standard 1.7.1: CI, releases, regression suite, CodeQL and Dependabot. The private-terms check on
  `main` passes with a warning until the list is added to this repository (a recorded exception).
- Licensed under GPL-3.0.

### Security
- A saved Home Assistant token is sent only to the server it was entered for: a new address needs the token again.
- The board connects to Home Assistant only once its dashboard file names entities (an empty list would ask for all).
- The settings page's lockout ends after 5 minutes however long the board has been running; a refused token is not
  tried again until a new address or token is saved; the PIN is made with the hardware entropy source on.
