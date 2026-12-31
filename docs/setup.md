# Setting up the E-Paper Dashboard

## 1. Wi-Fi

The browser installer asks for your Wi-Fi right after flashing. Skipped it? With no saved network (or when the saved
one can't be reached for a minute) the board opens a setup hotspot, `EPaper-xxxxxx`. Its password is the
12-character **hotspot key** on the setup screen (hold **USER** for two seconds). Join it and open `http://192.168.4.1/`. The hotspot closes
two minutes after the board joins your home network.

## 2. The settings page

`http://<the board's address>/` (shown on the setup screen; `http://epaper-xxxxxx.local/` usually works too).
Sign in as `admin` with the PIN.

- Every request needs the PIN. A browser that has entered the right PIN is remembered (a cookie, kept by the board
  across restarts, up to 8 browsers) and is never held back by someone else's wrong guesses. Everyone else shares
  30 wrong PINs, refilled at one every 10 seconds, however many network addresses they use. If someone is using
  that up, a new browser gets "Too many wrong PINs": hold **USER** on the board and open the **New device** address
  on the setup screen. For 3 minutes it takes 10 tries of its own that nobody without the screen can use up.
- Forms also carry a key that changes every time the board starts, so another web site can't submit them through
  your browser. If a form says it has expired, reload the page.
- The page is plain HTTP on your home network: anyone who can watch that network's traffic could read the PIN.
  Keep the board on a network you trust. The page answers one browser at a time, so someone on that network can
  also keep it busy; the screen and Home Assistant keep working.

## 3. Home Assistant

- **Address:** `http://homeassistant.local:8123`, `http://192.168.x.x:8123`, or your `https://` address. An `https://`
  address must have a certificate from a public authority (as Home Assistant Cloud and Let's Encrypt do): the board
  checks it against its built-in list and never accepts an unverified one. For a self-signed certificate use the
  local `http://` address instead. Over `http://` the token and the settings page's PIN cross your home network
  unencrypted, and a `.local` name is answered by whichever device on the network claims it, so prefer `https://`.
- **Token:** in Home Assistant, your profile, **Security**, **Long-lived access tokens**, **Create token**. Paste it
  once; the page never shows it again (leave the field empty to keep it). A new address needs the token entered
  again, so a saved token is only ever sent to the server it was entered for. Home Assistant may block an address
  after repeated failed sign-ins, so the board doesn't retry a refused token until you save a new address or token.
- The board connects only once its dashboard file names at least one entity, and asks Home Assistant for those
  entities only.
- **Publish this board's readings:** creates `sensor.<name>_temperature`, `_humidity` and `_battery` (the name is the
  device name in lower case, e.g. `sensor.kitchen_display_temperature`), updated every 5 minutes. Home Assistant keeps
  them until it restarts; the board recreates them within 5 minutes.

## 4. The dashboard file

JSON, pasted into the **Dashboard** box. It is checked before it is saved, and the page says exactly what's wrong
(`rooms[1].temperature: "sensor.Hall" is not an entity ID`). Every part is optional; at most 64 entities in all.

| Setting | What |
|---|---|
| `title` | Page title (default `Home`) |
| `weather` | A `weather.*` entity: condition and temperature now, today and tomorrow from its daily forecast |
| `temperature_unit` | `C` or `F`: the unit the board's own sensor is shown in |
| `board_sensor` | Name for a room row showing the board's own temperature and humidity (leave out to hide) |
| `rooms` | Up to 4: `name`, `temperature`, `humidity`, `co2` (entities) |
| `co2_warning`, `co2_alert` | CO2 levels for yellow and red (default 1000 and 1500 ppm) |
| `appliances` | Up to 4: `name`, `running` (entity whose state is one of `running_states`, default `on`/`run`/`running`), `finish` (timestamp sensor), `progress` (percent) |
| `finished_hold_minutes` | How long "Finished" shows after an appliance stops (default 60) |
| `car` | `name`, `battery` (percent), `range`, `charging`, `low_battery` (default 20), `details` (up to 6 `label`/`entity`/`decimals`), `notices` (up to 6 conditions, yellow by default) |
| `energy` | Up to 8: `label`, `entity`, `decimals` |
| `alerts` | Up to 16 conditions for the alert bar |
| `smoker` | `name`, `pit`, `pit_target`, `probes` (up to 6: `label`, `temp`, `target`) |
| `refresh_minutes` | How often an ordinary change may redraw the screen (default 30); the "Refreshed" date and time in the header updates at this rate too. The **Refresh every** box on the settings page overrides this once saved |
| `min_gap_seconds` | The shortest gap between any two refreshes (default 45) |

A **condition** (`alerts`, car `notices`) is `label` and `entity`, plus any of: `when` (states that make it true,
default `["on"]`), `above` and `below` (numbers), and `level` (`alert`, red, or `warning`, yellow). An entity that is
unavailable or unknown raises nothing.

Pages: **Home** always; **Energy** when there is `energy` or car `details`; **Smoker** when there is a `smoker`.

## 5. Updates

The board checks for a new release a few times a day and installs it at the hour set on the settings page (3 am by
default), or when you press **Install** there. It only takes the release build for its own panel, downloads it over
a verified HTTPS connection and checks it against the release's MD5 before switching to it; if anything fails, it
keeps running the version it has. Turn automatic updates off on the settings page if you'd rather choose.

## Troubleshooting

- **Screen blank or odd colours:** the build doesn't match the panel. Install the other build.
- **"offline" in the header:** the board lost Home Assistant; the setup screen's last line says why.
- **"--" instead of a value:** that entity is unavailable, or its ID in the dashboard file is wrong.
- **Serial log:** `pio device monitor` in `firmware/` (115200 baud).
