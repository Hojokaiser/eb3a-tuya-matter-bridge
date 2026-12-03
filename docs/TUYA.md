# Your own Tuya product, device and panel

The bridge talks to Tuya as a **TuyaLink** device (MQTT over TLS). Every bridge needs its own Tuya
**device** (Device ID + Device Secret), which belongs to a Tuya **product** that you create once. The
Smart Life screen for the product is the **panel** in [`panel/`](../panel/), which you upload as your own
MiniApp.

Tuya changes its websites now and then. If a menu has moved, look for the same words nearby.

## 1. Developer account and data centre

1. Open <https://platform.tuya.com/> and sign up (free).
2. Your Smart Life app account and the device must be in the **same data centre**. Smart Life shows yours
   under Me → Settings → Account and Security → Region. Europe is "Central Europe" for most people.
3. Note the MQTT server for that data centre; you'll enter it on the bridge:

   | Data centre | Server |
   |---|---|
   | Central Europe | `m1.tuyaeu.com` |
   | Western Europe | `m1-weaz.tuyaeu.com` |
   | Western America | `m1.tuyaus.com` |
   | Eastern America | `m1-ueaz.tuyaus.com` |
   | India | `m1.tuyain.com` |
   | China | `m1.tuyacn.com` |

## 2. Create the product

1. Product → Development → **Create**.
2. Pick a category that fits (for example under "Others" or "Energy"; the category only changes the icon
   and default name), give it a name such as **BLUETTI EB3A**.
3. As the **smart mode** choose **TuyaLink** (the device connects to Tuya by itself, no Tuya module).
4. Upload a product picture if you like; the panel shows its own picture of the EB3A anyway.

## 3. Add the functions (DPs)

On the product's **Function Definition** page, add these **custom functions**. The DP ID, identifier,
type and data transfer must match exactly; names are only labels.

For *Value* functions use step 1; *scale* is the number of decimals (scale 2 with 46 shows 0.46).

| DP ID | Identifier | Name | Type | Details | Data transfer |
|---|---|---|---|---|---|
| 101 | `battery_percent` | Battery | Value | 0 to 100 %, scale 0 | Report only |
| 102 | `ac_input_power` | Grid input | Value | 0 to 1200 W, scale 0 | Report only |
| 103 | `dc_input_power` | Solar input | Value | 0 to 300 W, scale 0 | Report only |
| 104 | `ac_output_power` | AC output | Value | 0 to 1200 W, scale 0 | Report only |
| 105 | `dc_output_power` | DC + USB output | Value | 0 to 300 W, scale 0 | Report only |
| 106 | `switch` | Switch | Bool |  | Send and report |
| 107 | `ac_output_on` | AC output switch | Bool |  | Send and report |
| 108 | `dc_output_on` | DC + USB switch | Bool |  | Send and report |
| 109 | `ble_connected` | Bluetooth connected | Bool |  | Report only |
| 110 | `ble_status` | Bluetooth status | String | max length 64 | Report only |
| 111 | `ac_input_voltage` | Grid voltage | Value | 0 to 300 V, scale 0 | Report only |
| 112 | `dc_input_voltage` | Solar voltage | Value | 0 to 400 V, scale 1 | Report only |
| 113 | `ac_input_current` | Grid current | Value | 0 to 500 A, scale 2 | Report only |
| 114 | `dc_input_current` | Solar current | Value | 0 to 1000 A, scale 2 | Report only |
| 115 | `light_mode` | LED mode | Enum | values: off, low, high, sos | Send and report |
| 116 | `charging_mode` | Charging mode | Enum | values: standard, silent, turbo | Send and report |
| 117 | `eco_on` | ECO mode | Bool |  | Send and report |
| 118 | `power_lifting_on` | Power lifting mode | Bool |  | Send and report |
| 119 | `arm_version` | ARM firmware | String | max length 16 | Report only |
| 120 | `dsp_version` | DSP firmware | String | max length 16 | Report only |
| 121 | `power_source` | Power source | Enum | values: grid, battery | Report only |
| 122 | `grid_connected` | Grid connected | Bool |  | Report only |
| 123 | `eco_shutdown` | ECO timer | Enum | values: 1h, 2h, 3h, 4h | Send and report |
| 124 | `time_remaining` | Time remaining | Value | 0 to 99999 min, scale 0 | Report only |
| 125 | `usable_capacity` | Usable capacity | Value | 0 to 400 Wh, scale 0 | Report only |
| 126 | `battery_health` | Battery health | Value | 0 to 150 %, scale 0 | Report only |
| 127 | `history_chunk` | History chunk | String | max length 512 | Report only |
| 129 | `wifi_rssi` | Wi-Fi signal | Value | -100 to 0 dBm, scale 0 | Report only |
| 130 | `ble_rssi` | Bluetooth signal | Value | -100 to 0 dBm, scale 0 | Report only |
| 131 | `charge_status` | Charge status | Enum | values: charging, full, grid, battery | Report only |
| 132 | `alert` | Alert | Enum | values: none, asleep, high_load, ac_tripped | Report only |
| 133 | `schedules` | Schedules | String | max length 1024 | Send and report |
| 134 | `bridge_info` | Bridge | String | max length 64 | Report only |
| 135 | `keep_awake` | Keep awake | Bool |  | Send and report |
| 136 | `ble_retry` | Retry Bluetooth | Bool |  | Send only |
| 137 | `serial_number` | Serial number | String | max length 32 | Report only |

DP 128 is not used any more; leave it out.

## 4. Add the device and enter it on the bridge

1. In the product: **Device Management** → **Register Device** (add a debug device). Each device needs a
   licence; new accounts get a few free debug licences, more have to be bought from Tuya.
2. Open the device's **Details** and copy the **Product ID**, **Device ID** and **Device Secret**
   (click Show). The *Bind Code* is something else; don't enter that as the secret.
3. On the bridge's web page: **Settings → Tuya app → Register your own device**. Paste the three values,
   choose the server from step 1, and save. The bridge restarts and should show *Tuya online* within a
   minute. "Tuya refused the Device ID or Device Secret" means one of them is wrong or incomplete.

Keep the Device Secret private. It never leaves the bridge once saved; the page doesn't show it again.

## 5. Your panel (the Smart Life screen)

1. Install the **Tuya MiniApp IDE** (Windows or macOS): see Tuya's
   [Quick Start](https://developer.tuya.com/en/miniapp/develop/ray/guide/start/smart) → *Install Tuya MiniApp IDE*.
2. On the MiniApp Developer Platform (<https://platform.tuya.com/miniapp/>) create a **Panel MiniApp**.
3. Install Node.js 18 or newer, then in the `panel/` folder run `npm install` (or `yarn`).
4. Open the `panel/` folder in the IDE, sign in **inside the IDE**, and link the project to your new
   MiniApp (project settings). Wait until the Compile tab shows `watcher.ready`.
5. Click **Upload**, enter a version (for example `1.0.0`; keep `panel/src/version.ts` the same) and upload.
6. On the MiniApp platform: **Versions → Dev Version → Submit for Review**. Review usually takes minutes to
   hours.
7. When it says *Passed*: **Release** → accept the agreement → **Full Release**.
8. In your product: **Device Panel** → choose **Self-developed panel** → pick your MiniApp.

Devices added to Smart Life before you set the panel may need to be removed and added again to show it.

## 6. Add the bridge to Smart Life

1. In Device Management, find your device and click **QR Code Binding** in its Operation column.
2. In Smart Life: **+** (top right) → **Scan** → scan that QR code.
3. The EB3A appears with your panel. Done.

## Troubleshooting

| What you see | Try |
|---|---|
| Bridge page says *Tuya offline* | Wrong server for your data centre, or wrong ID/secret. Check step 1 and 4. |
| Smart Life shows a plain list instead of the panel | Panel not released or not set on the product (step 5.7–5.8); remove and re-add the device. |
| Values look 10× or 100× off | The DP scale doesn't match the table. |
| Switches don't react | Data transfer must be *Send and report* for those DPs. |
| *Bluetooth: not connected* | EB3A off or asleep, too far away, or the BLUETTI app is connected. Tap **Try again**. |
