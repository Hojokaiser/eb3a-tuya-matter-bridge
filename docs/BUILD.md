# Building it yourself

You only need this if you want to change the code. Everyone else can use the ready-made firmware in the
[setup wizard](https://hojokaiser.github.io/eb3a-tuya-matter-bridge/).

## Firmware (ESP32-C6)

Tools: [PlatformIO](https://platformio.org/install/cli) (Python 3) and git. The project uses
[pioarduino](https://github.com/pioarduino/platform-espressif32) (Arduino core 4, ESP-IDF 6) and rebuilds
the core with its own `sdkconfig.custom` (Matter, Bluetooth and two TLS links need the memory). The first
build downloads and compiles a lot; allow 20–40 minutes. Later builds take a few minutes.

```powershell
cd firmware
copy src\config.example.h src\config.h      # then edit src\config.h if you like
$env:PLATFORMIO_CORE_DIR = 'C:\pio'           # Windows: keep paths short (MAX_PATH)
python -m platformio run -e c6 -t upload --upload-port COM7
```

- Build from **PowerShell or cmd**, not Git Bash (ESP-IDF's tools refuse MSYS shells).
- Windows path limit: Matter's file names are very long. Put the project in a short folder (for example
  `C:\e3`, or copy just `firmware/` there) or the build stops with *The system cannot find the path specified*.
- `src/config.h` is not in git. With empty Wi-Fi and placeholder Tuya values the bridge starts its setup
  hotspot and you enter everything on its page, exactly like the ready-made firmware.
- If a build fails after changing `sdkconfig.custom`, delete `firmware/sdkconfig.defaults` and
  `firmware/.pio` and build again.
- Serial monitor: `python -m platformio device monitor -b 115200`. Type `status` and Enter for Wi-Fi,
  Bluetooth and Tuya details.

### Make the web-flasher image

After a build, merge everything into one file at offset 0 for `docs/firmware/`:

```powershell
python tools/make_flasher_image.py C:\e3     # the folder you built in (default: firmware/)
```

### Main source files

| File | What it does |
|---|---|
| `main.cpp` | Bluetooth to the EB3A, Tuya MQTT, Matter, schedules, keep awake, status LED |
| `eb3a.cpp`, `modbus.cpp`, `BluettiEncryption.cpp` | EB3A registers, MODBUS framing, BLUETTI encrypted Bluetooth |
| `web.cpp` | Web page and JSON API (`/api/state`, `/api/set`, `/api/schedules`, `/api/wifi`, `/api/tuya`, `/api/matter`) |
| `wifimgr.cpp` | Wi-Fi with saved networks and the `EB3A-Setup` hotspot |
| `schedule.cpp` | Schedule format and rules |
| `history.cpp`, `gsheet.cpp` | On-board history and the optional Google Sheet upload |
| `dashboard_gz.h` | The web page, generated from `panel/` (don't edit by hand) |

## Panel and web page

```powershell
cd panel
npm install
npm run build:web          # web page -> firmware/src/dashboard_gz.h (rebuild the firmware afterwards)
npm run preview:web -- 192.168.1.50   # try the page on your PC against a running bridge
```

The Smart Life panel itself is built and uploaded by the Tuya MiniApp IDE, see [TUYA.md](TUYA.md#5-your-panel-the-smart-life-screen).
Check every screen at phone size (375 px wide) before uploading.
