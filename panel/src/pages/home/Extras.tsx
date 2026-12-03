// Rows and cards that only exist on the ESP32-hosted page: extra Wi-Fi and Bluetooth details (inside
// the folding cards on the Device tab) and the Google Sheet log (Settings tab). The Tuya app has
// nothing to show there, so these render nothing; the web build swaps in web/Extras.tsx.
export function WifiDetails() {
  return null;
}

export function BtDetails() {
  return null;
}

export function ExtrasSettings() {
  return null;
}

export function ExtrasHome() {
  return null;
}
