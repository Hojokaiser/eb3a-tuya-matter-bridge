// Copy this file to config.h (gitignored) and fill in your values.
#pragma once

// ---- Wi-Fi (2.4 GHz only) ----
#define WIFI_SSID ""  // "" = set it up on the bridge's hotspot page instead
#define WIFI_PASSWORD ""

// Fixed address on the home Wi-Fi (WIFI_SSID only; any other network uses DHCP). "" = always DHCP.
#define STATIC_IP ""  // e.g. "192.168.1.50"
#define STATIC_GATEWAY "192.168.1.1"
#define STATIC_SUBNET "255.255.255.0"
#define STATIC_DNS1 "192.168.1.1"
#define STATIC_DNS2 "8.8.8.8"

// ---- Bluetti ----
// Leave empty to connect to the first device whose BLE name starts with
// BLUETTI_NAME_PREFIX, or set the MAC, e.g. "aa:bb:cc:dd:ee:ff".
#define BLUETTI_MAC ""
#define BLUETTI_NAME_PREFIX "EB3A"
#define BLUETTI_POLL_MS 5000

// ---- Tuya (TuyaLink device credentials from the Tuya Developer Platform) ----
#define TUYA_PRODUCT_ID "your-product-id"
#define TUYA_DEVICE_ID "your-device-id"
#define TUYA_DEVICE_SECRET "your-device-secret"

// Must match the data center of the Tuya project / app account.
//   Central Europe: m1.tuyaeu.com     Western Europe: m1-weaz.tuyaeu.com
//   Western US:     m1.tuyaus.com     Eastern US:     m1-ueaz.tuyaus.com
//   India:          m1.tuyain.com     China:          m1.tuyacn.com
#define TUYA_MQTT_HOST "m1.tuyaeu.com"
#define TUYA_MQTT_PORT 8883

// Periodic report interval (ms). Changes are reported within 5 s.
#define TUYA_REPORT_MS 30000

// 1: scaled Value properties are sent as raw integers (230.1 V, scale 1 -> 2301).
// 0: sent as decimals. Check in Tuya Online Debugging which one displays correctly.
#define TUYA_VALUE_RAW 1

// Over-the-air (Wi-Fi) updates: set a password, then
//   python -m platformio run -e ota -t upload   (also set it in platformio.ini [env:ota])
#define OTA_PASSWORD "change-me"

// Setup hotspot, started when no known Wi-Fi can be reached for a minute (8+ characters)
#define AP_SSID "EB3A-Setup"
#define AP_PASSWORD "eb3asetup"

// 1 once DP 121-126 (power_source, grid_connected, eco_shutdown, time_remaining,
// usable_capacity, battery_health) exist on the Tuya product.
#define TUYA_UPS_DPS 1
