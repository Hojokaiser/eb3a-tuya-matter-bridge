# EB3A Tuya + Matter bridge

Use a **BLUETTI EB3A** power station from the **Smart Life / Tuya** app and **Google Home (Matter)**, with
its own web page on your home network. One small **ESP32-C6** board talks to the EB3A over Bluetooth and
to Tuya and Matter over Wi-Fi. No cloud of ours, no BLUETTI account needed.

> **Start here:** the setup wizard at **https://hojokaiser.github.io/eb3a-tuya-matter-bridge/** flashes the
> board from your browser and walks you through every website and app, one step at a time. You can close
> it and come back: it remembers which steps you have done.

## What you get

- **Smart Life app panel:** battery, power flow (grid, solar, AC, DC), switches for AC and DC/USB, LED,
  charging mode, ECO, history charts, schedules and timers, battery guard, keep awake.
- **Google Home / Matter:** AC and DC + USB as plugs, the LED as a dimmable light (up to 50 % = Low,
  above = High) and the grid as a contact sensor (closed = grid power on).
- **Web page** on the bridge itself (same look as the app), works without internet.
- **Schedules** run on the bridge: by time, battery level, grid on/off or solar, with "once", every day,
  weekdays, weekend or chosen days.
- **Keep awake:** the EB3A switches itself off about a minute after AC and DC are both off; the bridge can
  keep DC on to stop that.
- Optional: one-minute history in a **Google Sheet**.

## What you need

| Item | Notes |
|---|---|
| BLUETTI EB3A | Close enough to the bridge for Bluetooth (a few metres). Close the BLUETTI app first: the EB3A accepts one Bluetooth connection. |
| ESP32-C6 board with **16 MB flash** | For example an ESP32-C6 DevKitC-1 with 16 MB (N16). The firmware does not fit 4 or 8 MB boards. |
| USB cable | A data cable, not charge-only. |
| Computer with **Chrome or Edge** | For the web flasher (Web Serial). |
| 2.4 GHz Wi-Fi | The ESP32-C6 does not use 5 GHz. |
| Tuya Developer account | Free. You create your own Tuya product and device; see [docs/TUYA.md](docs/TUYA.md). |
| Smart Life app | On your phone, in the same region (data centre) as your Tuya Developer account. |

## Folders

| Folder | What it is |
|---|---|
| [`docs/`](docs/) | The setup wizard (GitHub Pages) and the guides. |
| [`firmware/`](firmware/) | ESP32-C6 firmware (PlatformIO, Arduino core 4 / ESP-IDF 6). |
| [`panel/`](panel/) | Smart Life panel (Tuya Ray MiniApp); `npm run build:web` also makes the bridge's web page. |
| [`gsheet/`](gsheet/) | Optional Google Sheet logger (Apps Script). |
| [`tools/`](tools/) | Small helper scripts. |

## Guides

- [Setup wizard](https://hojokaiser.github.io/eb3a-tuya-matter-bridge/): the easy way, step by step.
- [docs/TUYA.md](docs/TUYA.md): create your Tuya product, functions (DPs), device and panel.
- [docs/BUILD.md](docs/BUILD.md): build the firmware and panel yourself.
- [gsheet/README.md](gsheet/README.md): Google Sheet history.

## Good to know

- BLUETTI has stopped updating the EB3A. Its battery management sometimes cuts output early (well above
  0 %); the bridge can't change that.
- The EB3A doesn't report AC output, DC output or battery voltage over Bluetooth; the volts and amps shown
  for outputs are estimates (marked ≈).
- Matter uses test credentials, so Google Home calls the device "uncertified"; that's expected for a
  home-made device.
- Tuya gives a limited number of free device licences per developer account; one bridge uses one.

## Credits and licence

- BLUETTI Bluetooth encryption from [ytmytm/Bluetti_ESP32_Bridge](https://github.com/ytmytm/Bluetti_ESP32_Bridge) (GPL-3.0).
- EB3A register map checked against [warhammerkid/bluetti_mqtt](https://github.com/warhammerkid/bluetti_mqtt).
- Panel started from Tuya's panel template (MIT, see `panel/LICENSE`).

This project is licensed under the **GNU GPL v3.0** (see [LICENSE](LICENSE)). It is not made, endorsed or
supported by BLUETTI, Tuya, Google or the Connectivity Standards Alliance. Use it at your own risk.
