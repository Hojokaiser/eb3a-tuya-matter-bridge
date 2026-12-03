// BLUETTI EB3A -> Tuya (TuyaLink MQTT) bridge for ESP32-WROOM-32D.
//
//   EB3A --BLE (Modbus RTU, plaintext or encrypted)--> ESP32 --Wi-Fi/TLS MQTT--> Tuya Cloud --> Tuya app
//
// Reads the EB3A registers every BLUETTI_POLL_MS, reports them as TuyaLink
// properties every TUYA_REPORT_MS (sooner on change), and lets the app switch
// outputs and settings.
//
// Newer EB3A firmware encrypts BLE. The key exchange (BluettiEncryption.*) is
// taken from ytmytm/Bluetti_ESP32_Bridge (GPL-3.0); this file is therefore GPL-3.0 too.

// mbedtls 4: mbedtls_md_hmac (Tuya password) is declared only with this, before any mbedtls header
#define MBEDTLS_DECLARE_PRIVATE_IDENTIFIERS
#include <Arduino.h>
#include <ArduinoJson.h>
#include <BLE.h>  // core 4.0 Bluetooth library (NimBLE inside)
#include <Matter.h>
#include <app/server/Server.h>  // fabric count for /api/matter
#include <PubSubClient.h>
#include <WiFi.h>
#include "wifimgr.h"
#include <WiFiClientSecure.h>
#include <base64.h>
#include <LittleFS.h>
#include <mbedtls/md.h>
#include <time.h>
#include <esp_task_wdt.h>
#include <esp_mac.h>
#include <esp_wifi.h>
#include <esp_netif.h>
#include <esp_netif_net_stack.h>
#include <lwip/etharp.h>
#include <lwip/tcpip.h>

#include <vector>

#if __has_include("config.h")
#include "config.h"
static void rawKeep(uint16_t start, const uint8_t* d, size_t len);  // register capture, see /api/raw
static void rawSnapshot();
#else
#error "src/config.h missing: copy src/config.example.h to src/config.h and fill it in"
#endif

// 1: Value properties with a Tuya scale are sent as raw integers
//    (230.1 V with scale 1 -> 2301), like Tuya DP ranges. 0: send decimals.
#ifndef TUYA_VALUE_RAW
#define TUYA_VALUE_RAW 1
#endif

// 1: also report power_source (DP 121), grid_connected (122), eco_shutdown (123),
//    time_remaining (124), usable_capacity (125), battery_health (126).
//    Enable only once these functions exist on the Tuya product, or reports may be rejected.
#ifndef TUYA_UPS_DPS
#define TUYA_UPS_DPS 0
#endif

// 1: log every BLE notification and write as hex (diagnostics)
#ifndef BLE_DEBUG
#define BLE_DEBUG 0
#endif

#include "BluettiEncryption.h"
#include <Preferences.h>

#include "gsheet.h"
#include "schedule.h"
#include "history.h"
#include "web.h"

// Local time zone for day boundaries in the history (POSIX TZ). South Africa: UTC+2.
#ifndef TIMEZONE
#define TIMEZONE "SAST-2"
#endif
// EB3A AC outlets (230 V model) and DC outlet nominal voltage, for estimated output amps.
#ifndef AC_OUTPUT_NOMINAL_V
#define AC_OUTPUT_NOMINAL_V 230.0f
#endif
#ifndef DC_OUTPUT_NOMINAL_V
#define DC_OUTPUT_NOMINAL_V 12.0f
#endif

#include "battery.h"
#include "eb3a.h"
#include "modbus.h"

// register capture state (see "register capture" below)
static const eb3a::Block SCAN_BLOCKS[] = {{1, 9}, {50, 20}, {99, 70}, {169, 41}, {3000, 67}};
static const size_t SCAN_COUNT = sizeof(SCAN_BLOCKS) / sizeof(SCAN_BLOCKS[0]);
static const uint16_t RAW_N = 210 + 67;  // registers 0..209 and 3000..3066
static uint16_t rawRegs[RAW_N];
static uint32_t rawAt[RAW_N];            // millis() when each was last read (0 = never)
static size_t scanBlock = SCAN_COUNT;    // next scan block to send; COUNT = no scan running
static int8_t pendingScan = -1;          // scan block awaiting its reply
static uint8_t scanSkip = 0;             // bit per scan block the EB3A did not answer
static uint32_t lastScanMs = 0;
static bool scanActive = false;        // a capture pass is running


// ================================================================ BLE ====
static const BLEUUID SVC_UUID("0000ff00-0000-1000-8000-00805f9b34fb");
static const BLEUUID NOTIFY_UUID("0000ff01-0000-1000-8000-00805f9b34fb");
static const BLEUUID WRITE_UUID("0000ff02-0000-1000-8000-00805f9b34fb");

static const uint32_t REPLY_TIMEOUT_MS = 4000;
static const uint8_t MAX_MISSED_REPLIES = 3;
static const uint32_t BLE_RETRY_MS = 15000;           // normal retry
static const uint32_t BLE_RETRY_SLOW_MS = 60000;      // after "no reply" / failed handshake
static const uint32_t CHALLENGE_WAIT_MS = 5000;       // encrypted units send a challenge after subscribe; send nothing until then
static const uint32_t HANDSHAKE_TIMEOUT_MS = 30000;

static BLEClient bleClient;  // handle; empty until the first connection
static String blePeerMac;  // EB3A Bluetooth address, set on connect
static String blePeerName;  // its Bluetooth name (e.g. EB3A2300000000000)
static String bleTargetMac;  // chosen on the page (NVS "bleMac"); "" = first BLUETTI_NAME_PREFIX found
static BLERemoteCharacteristic writeChr;  // empty when not connected
static volatile bool bleConnected = false;

// Plaintext (old firmware) or encrypted (newer firmware) protocol, decided per connection.
enum class BleMode { Unknown, Plain, Encrypted };
static BleMode bleMode = BleMode::Unknown;
static uint32_t bleConnectedMs = 0;
static BluettiEncryption crypto;
static bool handshakeFailed = false;

// Each BLE notification is queued whole from the NimBLE task and handled in loop().
struct NotifyPacket {
  uint16_t len;
  uint8_t data[520];
};
static QueueHandle_t notifyQueue = nullptr;

// Reassembly buffers (loop task only)
static uint8_t rxBuf[600];   // plaintext Modbus bytes
static size_t rxLen = 0;
static uint8_t encBuf[600];  // encrypted frames
static size_t encLen = 0;

static eb3a::State state;
static uint32_t lastPollMs = 0;
static uint32_t cmdSentMs = 0;
static bool awaitingReply = false;
static uint16_t pendingReadStart = 0;  // 0 = last command was a write
static size_t pollBlock = eb3a::POLL_BLOCK_COUNT;  // index into POLL_BLOCKS; COUNT = cycle done
static uint8_t missedReplies = 0;
static bool encryptedSuspected = false;  // no/invalid replies
static bool loggedDeviceType = false;

// Register writes requested from Tuya. Filled from mqtt.loop() (same task as loop()).
struct PendingWrite {
  uint16_t reg, value;
};
static PendingWrite writeQueue[8];
static size_t writeCount = 0;

static uint32_t lastAcCmdMs = 0;  // when the bridge last switched AC (app, page or schedule)
static volatile bool bleRetryNow = false;  // "Try again" in the app / page: reconnect without waiting (DP 136)
static bool keepAwake = true;   // keep the EB3A from switching itself off on battery (DP 135, see keepAwakeTick)
static bool ledEnabled = true;  // status LED on the C6 board (NVS "led"; page/API key "statusled")
static uint32_t ledFlashMs = 0;  // status LED: white flash when a command goes to the EB3A
static void queueWrite(uint16_t reg, uint16_t value) {
  ledFlashMs = millis();
  if (reg == eb3a::REG_AC_OUTPUT_CTRL) lastAcCmdMs = millis();
  for (size_t i = 0; i < writeCount; i++) {
    if (writeQueue[i].reg == reg) {  // newest value wins
      writeQueue[i].value = value;
      return;
    }
  }
  if (writeCount < sizeof(writeQueue) / sizeof(writeQueue[0])) writeQueue[writeCount++] = {reg, value};
}

static volatile bool forceReport = true;
bool setSchedules(const String& text, const char* from);  // schedules, see "schedules" below
static bool schedReport = true;  // send DP 133 "schedules" with the next report
static bool alertReport = true;  // send DP 132 "alert" with the next report
static void extraReport();
// This bridge, for the Device tab: chip and firmware (DP 134 "bridge_info", and /api/state "bridge")
#define BRIDGE_FW "2.0.0"
static bool bridgeReport = true;
static String bridgeInfo() {
  return String(ESP.getChipModel()) + " · " + BRIDGE_FW;
}
static bool localNow(struct tm& t);

// Battery runtime / usable capacity (measurement kept in NVS flash)
static battery::Tracker tracker;
static Preferences prefs;

// Running from the battery: no grid power and no solar/car input.
static bool onBattery() { return state.valid && !eb3a::gridConnected(state) && state.dcInputW == 0; }
static float outputWatts() { return (float)state.acOutputW + (float)state.dcOutputW; }
// What the battery delivers for the present output: AC through the inverter (about 90 % efficient
// plus ~10 W to keep it running) and DC/USB through converters (~92 %). Matches the 2026-11-24 test:
// a 45 W fan on AC took 84.8 Wh at the socket for a 41 % drop (~110 Wh from the battery).
static const float INVERTER_EFF = 0.90f, INVERTER_IDLE_W = 10.0f, DC_EFF = 0.92f;
static float batteryDrawW() {
  float w = state.dcOutputW / DC_EFF;
  if (state.acOutputOn) w += state.acOutputW / INVERTER_EFF + INVERTER_IDLE_W;
  return w;
}

// Deep standby: after a while the EB3A can drop AC and its Bluetooth goes very faint (about -105 dBm
// instead of -50) and refuses most connection attempts. The bridge keeps retrying quickly; the
// "asleep" status tells the user why data stopped and that a button press on the unit wakes it.
static bool bleEverConnected = false;
static uint32_t bleLostMs = 0;
static int bleSeenRssi = 0;        // signal of the last advertisement seen (0 = not seen)
static uint8_t bleFailStreak = 0;  // failed connection attempts since the last success

static void onBleDisconnect(BLEClient&, const BLEConnInfo&, uint8_t reason) {
  bleConnected = false;
  bleLostMs = millis();
  awaitingReply = false;
  forceReport = true;
  Serial.printf("[BLE] disconnected (reason 0x%02x)\n", reason);
}

static void onNotify(BLERemoteCharacteristic&, const uint8_t* data, size_t len, BLESubscription) {
  static NotifyPacket p;  // NimBLE host task only: one callback at a time
  if (!notifyQueue) return;
  p.len = (uint16_t)(len < sizeof(p.data) ? len : sizeof(p.data));
  memcpy(p.data, data, p.len);
  if (xQueueSend(notifyQueue, &p, 0) != pdTRUE) Serial.println("[BLE] notify queue full, packet dropped");
}

static void printHex(const char* prefix, const uint8_t* d, size_t n) {
  Serial.printf("%s (%u bytes): %s\n", prefix, (unsigned)n, bluetti_hex(d, n, 24).c_str());
}

static void markEncryptedOrNoReply(const char* why) {
  if (!encryptedSuspected) {
    Serial.printf("[BLE] %s -> ble_status=encrypted_or_no_reply\n", why);
  }
  encryptedSuspected = true;
  forceReport = true;
}

static void bleDrop(const char* why) {
  Serial.printf("[BLE] dropping connection: %s\n", why);
  if (bleClient) bleClient.disconnect();
  bleConnected = false;
  awaitingReply = false;
}

// ---- choosing the BLUETTI unit from the page (Settings > BLUETTI device)
struct BleSeen {
  String name, mac;
  int rssi;
};
static std::vector<BleSeen> bleSeen;
static bool bleListScanning = false;

static bool looksLikeBluetti(const String& n) {
  // BLUETTI units advertise their model + serial, e.g. EB3A2300000000000, AC180..., EP500...
  static const char* prefixes[] = {"EB", "AC", "EP", "EL", "AP", "PV"};
  if (n.length() < 10) return false;
  for (const char* p : prefixes)
    if (n.startsWith(p)) return isdigit((unsigned char)n[n.length() - 1]);
  return false;
}

static void bleListDone(BLEScan::Results& res) {
  if (!bleListScanning) return;  // the connect scan finished, not the list scan
  bleSeen.clear();
  for (size_t i = 0; i < res.size(); i++) {
    BLEAdvertisedDevice d = res.getDevice(i);
    if (!looksLikeBluetti(d.getName())) continue;
    String mac = d.getAddress().toString();
    bleSeen.push_back({d.getName(), mac, d.getRSSI()});
  }
  // the unit we are connected to doesn't advertise while connected: list it too
  if (bleConnected && blePeerMac.length()) {
    bool have = false;
    for (auto& b : bleSeen) have |= b.mac == blePeerMac;
    if (!have) bleSeen.push_back({blePeerName, blePeerMac, bleClient ? (int)bleClient.getRSSI() : -60});
  }
  std::sort(bleSeen.begin(), bleSeen.end(), [](const BleSeen& a, const BleSeen& b) { return a.rssi > b.rssi; });
  BLE.getScan().clearResults();
  bleListScanning = false;
}

void bleListStart() {
  if (bleListScanning || !BLE.isInitialized()) return;
  BLEScan scan = BLE.getScan();
  if (scan.isScanning()) return;  // the connect scan is running; try again in a moment
  scan.setActiveScan(true);
  bleListScanning = true;
  if (!scan.start(5000, false)) bleListScanning = false;  // bleListDone() (onComplete) ends it
}

void bleListResult(JsonObject o) {
  if (bleListScanning) {
    o["scanning"] = true;
    return;
  }
  JsonArray arr = o["devices"].to<JsonArray>();
  for (auto& b : bleSeen) {
    JsonObject e = arr.add<JsonObject>();
    e["name"] = b.name;
    e["mac"] = b.mac;
    e["rssi"] = b.rssi;
  }
}

/** "auto" or an address: saved, then the bridge reconnects to that unit. */
void bleSetTarget(const String& macIn) {
  String mac = macIn;
  mac.toLowerCase();
  if (mac == "auto") mac = "";
  bleTargetMac = mac;
  prefs.putString("bleMac", mac);
  Serial.printf("[BLE] target set to %s\n", mac.length() ? mac.c_str() : "auto (first found)");
  if (bleConnected && mac.length() && mac != blePeerMac) bleDrop("switching to another BLUETTI unit");
}

static bool bleConnect() {
  Serial.println("[BLE] scanning...");
  BLEScan scan = BLE.getScan();
  if (scan.isScanning()) scan.stop();
  bleListScanning = false;
  scan.setActiveScan(true);
  // the C6 has one radio for Wi-Fi and Bluetooth: listen a fifth of the time so Wi-Fi (web page,
  // Matter, Tuya) keeps working while the EB3A is asleep and the bridge keeps looking for it
  scan.setInterval(160);
  scan.setWindow(32);
  BLEScan::Results res = scan.startBlocking(6000);

  String wantMac = bleTargetMac;
  wantMac.toLowerCase();
  int found = -1;
  for (size_t i = 0; i < res.size(); i++) {
    BLEAdvertisedDevice d = res.getDevice(i);
    String mac = d.getAddress().toString();
    bool match = wantMac.length() ? (mac == wantMac) : d.getName().startsWith(BLUETTI_NAME_PREFIX);
    if (match) {
      Serial.printf("[BLE] found %s (%s) rssi %d\n", d.getName().c_str(), mac.c_str(), d.getRSSI());
      bleSeenRssi = d.getRSSI();
      blePeerMac = mac;
      blePeerName = d.getName();
      found = (int)i;
      break;
    }
  }
  if (found < 0) {
    scan.clearResults();
    bleSeenRssi = 0;
    if (bleFailStreak < 255) bleFailStreak++;
    Serial.println("[BLE] EB3A not found (asleep? press a button on it)");
    return false;
  }

  BLEAdvertisedDevice dev = res.getDevice(found);
  if (!bleClient) {
    bleClient = BLE.createClient();
    bleClient.onDisconnect(onBleDisconnect);
  }
  // A sleeping EB3A answers only some connection requests: try a few times right away.
  bool ok = false;
  for (int attempt = 0; attempt < 3 && !ok; attempt++) {
    ok = (bool)bleClient.connect(dev, 10000);
    esp_task_wdt_reset();
  }
  scan.clearResults();
  if (!ok) {
    if (bleFailStreak < 255) bleFailStreak++;
    Serial.printf("[BLE] connect failed x3 (rssi %d: EB3A asleep, or the BLUETTI app is connected)\n",
                  bleSeenRssi);
    return false;
  }
  bleFailStreak = 0;

  bleClient.discoverServices();
  BLERemoteService svc = bleClient.getService(SVC_UUID);
  BLERemoteCharacteristic notifyChr = svc ? svc.getCharacteristic(NOTIFY_UUID) : BLERemoteCharacteristic();
  writeChr = svc ? svc.getCharacteristic(WRITE_UUID) : BLERemoteCharacteristic();
  if (!notifyChr || !writeChr || !notifyChr.canNotify()) {
    Serial.println("[BLE] service 0xFF00 / characteristics FF01,FF02 missing");
    bleClient.disconnect();
    return false;
  }

  // Fresh protocol state before notifications can arrive
  crypto.reset();
  bleMode = BleMode::Unknown;
  handshakeFailed = false;
  rxLen = encLen = 0;
  xQueueReset(notifyQueue);
  awaitingReply = false;
  missedReplies = 0;
  lastPollMs = 0;
  pollBlock = eb3a::POLL_BLOCK_COUNT;
  bleConnectedMs = millis();

  Serial.printf("[BLE] FF01 notify=%d indicate=%d read=%d | FF02 write=%d writeNoRsp=%d read=%d\n",
                notifyChr.canNotify(), notifyChr.canIndicate(), notifyChr.canRead(),
                writeChr.canWrite(), writeChr.canWriteNoResponse(), writeChr.canRead());

  // Same order as ytmytm/Bluetti_ESP32_Bridge: read FF02 once (if readable), then subscribe.
  if (writeChr.canRead()) {
    String v = writeChr.readValue();
    printHex("[BLE] FF02 read", (const uint8_t*)v.c_str(), v.length());
  }
  // The EB3A needs the CCCD written WITH response (it ignores a write without response); the core
  // library's subscribe() always writes it with response.
  if (!notifyChr.subscribe(BLESubscription::Notify, onNotify)) {
    Serial.println("[BLE] subscribe failed");
    bleClient.disconnect();
    return false;
  }
  Serial.println("[BLE] subscribed to FF01 notifications");

  bleConnected = true;
  bleEverConnected = true;
  forceReport = true;
  Serial.printf("[BLE] connected (MTU %u), waiting for key-exchange challenge...\n",
                bleClient.getMTU());
  return true;
}

// Send one 8-byte Modbus command, encrypted if the unit uses encryption.
static void sendCommand(const uint8_t* cmd, uint16_t readStart) {
  if (!bleConnected || !writeChr) return;
  bool ok;
  if (bleMode == BleMode::Encrypted) {
    std::vector<uint8_t> enc;
    if (!crypto.encryptCommand(cmd, 8, enc)) {
      Serial.printf("[ENC] encrypt error: %s\n", crypto.lastError());
      return;
    }
    ok = (bool)writeChr.writeValue(enc.data(), enc.size(), true);
  } else {
    rxLen = 0;
    ok = (bool)writeChr.writeValue(cmd, 8, writeChr.canWrite());
  }
#if BLE_DEBUG
  printHex(ok ? "[BLE] tx" : "[BLE] tx FAILED", cmd, 8);
#endif
  if (ok) {
    awaitingReply = true;
    pendingReadStart = readStart;
    cmdSentMs = millis();
  }
}

static void blePollOrCommand() {
  if (!bleConnected || awaitingReply) return;

  if (bleMode == BleMode::Unknown) {
    if (millis() - bleConnectedMs < CHALLENGE_WAIT_MS) return;
    bleMode = BleMode::Plain;
    static uint32_t loggedForConn = 0;
    if (loggedForConn != bleConnectedMs) {
      loggedForConn = bleConnectedMs;
      Serial.println("[BLE] no key-exchange challenge -> plaintext protocol");
    }
  }
  if (bleMode == BleMode::Encrypted && !crypto.isReadyForCommands()) {
    if (millis() - bleConnectedMs > HANDSHAKE_TIMEOUT_MS) {
      Serial.printf("[ENC] handshake timed out in state %s\n", crypto.stateName());
      handshakeFailed = true;
      forceReport = true;
      bleDrop("handshake timeout");
    }
    return;
  }

  uint8_t cmd[8];
  if (writeCount > 0) {
    PendingWrite w = writeQueue[0];
    for (size_t i = 1; i < writeCount; i++) writeQueue[i - 1] = writeQueue[i];
    writeCount--;
    modbus::buildWrite(cmd, w.reg, w.value);
    Serial.printf("[BLE] write reg %u = %u\n", w.reg, w.value);
    sendCommand(cmd, 0);
    return;
  }

  // Start a new poll cycle every BLUETTI_POLL_MS; its blocks are sent back to back.
  if (pollBlock >= eb3a::POLL_BLOCK_COUNT) {
    // between poll cycles, once a minute: the read-only register capture (see "register capture")
    if (scanBlock >= SCAN_COUNT && millis() - lastScanMs > 60000 && state.valid) {
      lastScanMs = millis();
      scanBlock = 0;
      scanActive = true;
    }
    while (scanBlock < SCAN_COUNT && (scanSkip >> scanBlock & 1)) scanBlock++;
    if (scanActive && scanBlock >= SCAN_COUNT) {  // every block answered or skipped: save the pass
      scanActive = false;
      rawSnapshot();
    }
    if (scanBlock < SCAN_COUNT) {
      const eb3a::Block& sb = SCAN_BLOCKS[scanBlock];
      pendingScan = (int8_t)scanBlock++;
      modbus::buildRead(cmd, sb.start, sb.count);
      sendCommand(cmd, sb.start);
      return;
    }
    if (lastPollMs && millis() - lastPollMs < BLUETTI_POLL_MS) return;
    lastPollMs = millis();
    pollBlock = 0;
  }
  const eb3a::Block& b = eb3a::POLL_BLOCKS[pollBlock++];
  modbus::buildRead(cmd, b.start, b.count);
  sendCommand(cmd, b.start);
}

// A complete, CRC-valid Modbus reply. Returns true when registers were parsed.
static bool handleModbusFrame(const uint8_t* f, size_t n) {
  (void)n;
  awaitingReply = false;
  missedReplies = 0;
  if (encryptedSuspected) forceReport = true;
  encryptedSuspected = false;
  bool updated = false;
  uint8_t fn = f[1];
  if (pendingScan >= 0) {
    if (fn & 0x80) scanSkip |= 1 << pendingScan;  // the EB3A refuses this range: skip it from now on
    pendingScan = -1;
  }
  if (fn == 0x03 && pendingReadStart) {
    updated = eb3a::parse(pendingReadStart, f + 3, f[2], state);
    rawKeep(pendingReadStart, f + 3, f[2]);
    if (!loggedDeviceType && state.valid && state.validDetails) {
      char arm[16], dsp[16];
      eb3a::versionString(state.armVersionRaw, arm, sizeof(arm));
      eb3a::versionString(state.dspVersionRaw, dsp, sizeof(dsp));
      Serial.printf("[BLE] device type '%s', ARM %s, DSP %s, raw ACV %u, raw DCV %u\n",
                    state.deviceType, arm, dsp, state.acInputVoltageRaw, state.dcInputVoltageRaw);
      loggedDeviceType = true;
    }
  } else if (fn == 0x06) {
    lastPollMs = 0;  // re-poll right away so the new state gets reported
    pollBlock = eb3a::POLL_BLOCK_COUNT;
  } else if (fn & 0x80) {
    Serial.printf("[BLE] modbus exception 0x%02X\n", f[2]);
  }
  return updated;
}

// One complete encrypted (or key-exchange) frame from the EB3A.
static bool handleEncryptedFrame(const uint8_t* d, size_t n) {
  std::vector<uint8_t> reply, plain;
  BluettiEncryption::State before = crypto.state();
  if (!crypto.processIncoming(d, n, reply, plain)) {
    Serial.printf("[ENC] error: %s\n", crypto.lastError());
    printHex("[ENC] frame", d, n);
    handshakeFailed = true;
    forceReport = true;
    bleDrop("encryption error");
    return false;
  }
  if (crypto.state() != before) {
    Serial.printf("[ENC] state -> %s\n", crypto.stateName());
    if (crypto.isReadyForCommands()) {
      Serial.println("[ENC] secure session established");
      forceReport = true;
    }
  }
  if (!reply.empty()) {
    bool ok = (bool)writeChr.writeValue(reply.data(), reply.size(), false);
#if BLE_DEBUG
    printHex(ok ? "[ENC] handshake tx" : "[ENC] handshake tx FAILED", reply.data(), reply.size());
#endif
    return false;
  }
  if (plain.empty() || !awaitingReply) return false;

  int st = modbus::frameStatus(plain.data(), plain.size());
  if (st <= 0) {
    printHex("[ENC] decrypted reply is not a valid Modbus frame", plain.data(), plain.size());
    awaitingReply = false;
    return false;
  }
  return handleModbusFrame(plain.data(), (size_t)st);
}

static bool processEncryptedBytes(const uint8_t* d, size_t n) {
  if (encLen + n > sizeof(encBuf)) encLen = 0;  // overflow: resync
  memcpy(encBuf + encLen, d, n);
  encLen += n;

  bool updated = false;
  while (encLen >= 2) {
    size_t total;
    if (encBuf[0] == 0x2a && encBuf[1] == 0x2a) {
      total = encLen;  // plain key-exchange message: always one notification
    } else {
      size_t plainLen = ((size_t)encBuf[0] << 8) | encBuf[1];
      total = bluetti_encrypted_frame_size(plainLen, crypto.isReadyForCommands());
      if (total > sizeof(encBuf)) {
        encLen = 0;
        break;
      }
      if (encLen < total) break;  // wait for more fragments
    }
    updated |= handleEncryptedFrame(encBuf, total);
    if (!bleConnected) {
      encLen = 0;
      break;
    }
    memmove(encBuf, encBuf + total, encLen - total);
    encLen -= total;
  }
  return updated;
}

static bool processPlainBytes(const uint8_t* d, size_t n) {
  if (!awaitingReply) return false;  // unsolicited
  if (rxLen + n > sizeof(rxBuf)) rxLen = 0;
  memcpy(rxBuf + rxLen, d, n);
  rxLen += n;
  int st = modbus::frameStatus(rxBuf, rxLen);
  if (st == 0) return false;  // wait for more notification fragments
  if (st < 0) {
    printHex("[BLE] unexpected data", rxBuf, rxLen);
    rxLen = 0;
    awaitingReply = false;
    markEncryptedOrNoReply("reply is not a Modbus frame");
    return false;
  }
  bool updated = handleModbusFrame(rxBuf, (size_t)st);
  rxLen = 0;
  return updated;
}

// Handle queued notifications and reply timeouts. Returns true when fresh registers were parsed.
static bool bleProcessRx() {
  static NotifyPacket p;
  bool updated = false;
  while (bleConnected && xQueueReceive(notifyQueue, &p, 0) == pdTRUE) {
#if BLE_DEBUG
    printHex("[BLE] rx", p.data, p.len);
#endif
    bool kex = p.len >= 2 && p.data[0] == 0x2a && p.data[1] == 0x2a;
    if (bleMode == BleMode::Unknown) {
      if (kex) {
        bleMode = BleMode::Encrypted;
        Serial.println("[ENC] key-exchange challenge received -> encrypted protocol");
      } else {
        printHex("[BLE] unexpected first notification", p.data, p.len);
        continue;
      }
    }
    if (bleMode == BleMode::Encrypted) {
      updated |= processEncryptedBytes(p.data, p.len);
    } else {
      updated |= processPlainBytes(p.data, p.len);
    }
  }

  if (bleConnected && awaitingReply && millis() - cmdSentMs > REPLY_TIMEOUT_MS) {
    awaitingReply = false;
    rxLen = encLen = 0;
    if (pendingScan >= 0) {  // an unknown range got no answer: skip it, the link itself is fine
      Serial.printf("[RAW] no reply for registers %u..: skipped\n", SCAN_BLOCKS[pendingScan].start);
      scanSkip |= 1 << pendingScan;
      pendingScan = -1;
    } else if (++missedReplies >= MAX_MISSED_REPLIES) {
      markEncryptedOrNoReply("no replies to 3 polls");
      bleDrop("no replies");
    }
  }
  return updated;
}

// =============================================================== Tuya ====
static WiFiClientSecure tls;
static PubSubClient mqtt(tls);
static String topicReport, topicSet;
static uint32_t lastReportMs = 0;
static uint32_t msgCounter = 0;
static void netOk();                  // network health, see "network health" below
static void netFail(const char* what);

static String hmacSha256Hex(const char* key, const String& msg) {
  uint8_t out[32];
  mbedtls_md_hmac(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), (const uint8_t*)key,
                  strlen(key), (const uint8_t*)msg.c_str(), msg.length(), out);
  char hex[65];
  for (int i = 0; i < 32; i++) sprintf(hex + i * 2, "%02x", out[i]);
  return String(hex);
}

// Cloud -> device: {"msgId":"..","time":..,"data":{"ac_output_on":true}}
static void onMqtt(char* topic, byte* payload, unsigned int len) {
  if (topicReport + "_response" == topic) {  // Tuya's answer to a report: log only problems
    // payload is not NUL-terminated: search only within len
    if (len < 400 && !memmem(payload, len, "\"code\":0", 8) && memmem(payload, len, "\"code\"", 6))
      Serial.printf("[TUYA] report reply: %.*s\n", (int)len, (const char*)payload);
    return;
  }
  if (topicSet != topic) return;
  Serial.printf("[TUYA] set: %.*s\n", (int)len, (const char*)payload);
  JsonDocument doc;
  if (deserializeJson(doc, payload, len)) return;
  JsonObject data = doc["data"];
  if (data.isNull()) return;
  auto setBool = [&](const char* key, uint16_t reg) {
    if (data[key].is<bool>()) queueWrite(reg, data[key].as<bool>() ? 1 : 0);
  };
  setBool("ac_output_on", eb3a::REG_AC_OUTPUT_CTRL);
  setBool("switch", eb3a::REG_AC_OUTPUT_CTRL);  // DP 106: device-list button in Smart Life
  setBool("dc_output_on", eb3a::REG_DC_OUTPUT_CTRL);
  setBool("eco_on", eb3a::REG_ECO_ON);
  setBool("power_lifting_on", eb3a::REG_POWER_LIFTING);
  // DP 135 keep_awake: the bridge's own setting (not an EB3A register)
  // DP 136 ble_retry (send only): "Try again" on the Bluetooth chip
  if (data["ble_retry"].is<bool>() && data["ble_retry"].as<bool>()) {
    Serial.println("[BLE] reconnect requested from the app");
    bleRetryNow = true;
  }
  if (data["keep_awake"].is<bool>()) {
    keepAwake = data["keep_awake"].as<bool>();
    prefs.putBool("awake", keepAwake);
    Serial.printf("[AWAKE] keep awake %s (from the app)\n", keepAwake ? "on" : "off");
    forceReport = true;
  }
  // DP 128 power_off is ignored on purpose: once off, the EB3A's Bluetooth is off too and only its own
  // button brings it back, so the bridge never switches the whole unit off (outputs only).
  if (data["power_off"].is<bool>()) Serial.println("[TUYA] power off request ignored (not supported)");
  if (data["light_mode"].is<const char*>()) {
    int v = eb3a::ledModeFromName(data["light_mode"].as<const char*>());
    if (v >= 0) queueWrite(eb3a::REG_LED_MODE, (uint16_t)v);
  }
  if (data["charging_mode"].is<const char*>()) {
    int v = eb3a::chargingModeFromName(data["charging_mode"].as<const char*>());
    if (v >= 0) queueWrite(eb3a::REG_CHARGING_MODE, (uint16_t)v);
  }
  if (data["eco_shutdown"].is<const char*>()) {
    int v = eb3a::ecoShutdownFromName(data["eco_shutdown"].as<const char*>());
    if (v >= 0) queueWrite(eb3a::REG_ECO_SHUTDOWN, (uint16_t)v);
  }
  if (data["schedules"].is<const char*>()) {  // DP 133: the whole list, replaced at once
    setSchedules(String(data["schedules"].as<const char*>()), "app");
    schedReport = true;  // echo back what was saved (or the old list if it was rejected)
  }
}

// Serial test commands (115200 baud, end with Enter):
//   light off|low|high|sos   ac on|off   dc on|off   eco on|off   eco 1h..4h
//   charge standard|silent|turbo   lifting on|off   status
static void handleSerialCommand(String line) {
  line.trim();
  line.toLowerCase();
  if (!line.length()) return;
  if (line == "tls") {  // memory test: TLS handshake with the Tuya broker (no MQTT login), then close
    auto mem = [](const char* w) {
      Serial.printf("[TLS] %s: free %u KB, lowest %u KB, largest block %u KB\n", w, ESP.getFreeHeap() / 1024,
                    ESP.getMinFreeHeap() / 1024, ESP.getMaxAllocHeap() / 1024);
    };
    mem("before");
    WiFiClientSecure t;
    t.setInsecure();
    uint32_t t0 = millis();
    bool ok = t.connect(TUYA_MQTT_HOST, TUYA_MQTT_PORT);
    Serial.printf("[TLS] connect %s in %u ms\n", ok ? "OK" : "FAILED", (unsigned)(millis() - t0));
    mem("connected");
    t.stop();
    mem("closed");
    return;
  }
  int sp = line.indexOf(' ');
  String cmd = sp < 0 ? line : line.substring(0, sp);
  String arg = sp < 0 ? "" : line.substring(sp + 1);
  bool on = arg == "on" || arg == "1";
  bool onOff = on || arg == "off" || arg == "0";
  if (cmd == "statusled") {  // the board's status LED: statusled on|off
    webApplySetting("statusled", arg);
    return;
  }
  int v = -1;
  uint16_t reg = 0;
  if (cmd == "light") {
    v = eb3a::ledModeFromName(arg.c_str());
    reg = eb3a::REG_LED_MODE;
  } else if (cmd == "ac" && onOff) {
    v = on;
    reg = eb3a::REG_AC_OUTPUT_CTRL;
  } else if (cmd == "dc" && onOff) {
    v = on;
    reg = eb3a::REG_DC_OUTPUT_CTRL;
  } else if (cmd == "eco" && onOff) {
    v = on;
    reg = eb3a::REG_ECO_ON;
  } else if (cmd == "eco") {
    v = eb3a::ecoShutdownFromName(arg.c_str());
    reg = eb3a::REG_ECO_SHUTDOWN;
  } else if (cmd == "charge") {
    v = eb3a::chargingModeFromName(arg.c_str());
    reg = eb3a::REG_CHARGING_MODE;
  } else if (cmd == "lifting" && onOff) {
    v = on;
    reg = eb3a::REG_POWER_LIFTING;
  } else if (cmd == "reg") {
    // Test only (USB serial, not on the page): "reg 3062 1" writes one register of the EB3A's
    // writable block 3000..3066 to find out what an unknown one does. 3060 (power off) is refused.
    int sp2 = arg.indexOf(' ');
    long r = sp2 > 0 ? arg.substring(0, sp2).toInt() : 0;
    long val = sp2 > 0 ? arg.substring(sp2 + 1).toInt() : -1;
    if (r >= 3000 && r <= 3066 && r != eb3a::REG_POWER_OFF && val >= 0 && val <= 65535) {
      reg = (uint16_t)r;
      v = (int)val;
    }
  } else if (cmd == "status") {
    wifi_ap_record_t ap = {};
    wifi_ps_type_t ps = WIFI_PS_NONE;
    esp_wifi_get_ps(&ps);
    if (esp_wifi_sta_get_ap_info(&ap) == ESP_OK)
      Serial.printf("[CMD] wifi ap %02x:%02x:%02x:%02x:%02x:%02x ch %d rssi %d ps %d ip %s\n", ap.bssid[0], ap.bssid[1],
                    ap.bssid[2], ap.bssid[3], ap.bssid[4], ap.bssid[5], ap.primary, ap.rssi, (int)ps,
                    WiFi.localIP().toString().c_str());
    Serial.printf("[CMD] ble=%d mode=%d battery=%u%% acIn=%uW acOut=%uW(%s) dcOut=%uW(%s) "
                  "light=%s eco=%d/%s grid=%d\n",
                  (int)bleConnected, (int)bleMode, state.batteryPercent, state.acInputW,
                  state.acOutputW, state.acOutputOn ? "on" : "off", state.dcOutputW,
                  state.dcOutputOn ? "on" : "off",
                  eb3a::ledModeName(state.ledMode) ? eb3a::ledModeName(state.ledMode) : "?",
                  (int)state.ecoOn,
                  eb3a::ecoShutdownName(state.ecoShutdown) ? eb3a::ecoShutdownName(state.ecoShutdown) : "?",
                  (int)eb3a::gridConnected(state));
    Serial.printf("[CMD] onBattery=%d out=%.0fW remaining=%d min | capacity=%.0f Wh health=%.0f%% "
                  "(%u measurements) session=%d %.1f Wh over %.1f%%\n",
                  (int)onBattery(), outputWatts(),
                  tracker.minutesRemaining(state.batteryPercent, onBattery(), outputWatts()),
                  tracker.capacityWh(), tracker.healthPercent(), tracker.measurements(),
                  (int)tracker.inSession(), tracker.sessionWh(),
                  tracker.sessionDrop(state.batteryPercent));
    return;
  }
  if (v < 0 || !reg) {
    Serial.printf("[CMD] unknown: '%s'\n", line.c_str());
    return;
  }
  Serial.printf("[CMD] %s -> reg %u = %d\n", line.c_str(), reg, v);
  queueWrite(reg, (uint16_t)v);
}

// ---- register capture (read-only; only Modbus reads, nothing is written to the EB3A)
// Keeps every register the EB3A sends, including ranges bluetti_mqtt reads for logging but does not
// map for the EB3A (1..9, 50..69, 99..209, 3000..3066), so unknown values can be studied before use.
// /api/raw = latest values; /api/raw/log = one snapshot a minute on LittleFS (newest ~6 hours).
static int rawIndex(uint16_t reg) {
  if (reg < 210) return reg;
  if (reg >= 3000 && reg < 3067) return 210 + (reg - 3000);
  return -1;
}
static uint16_t rawReg(int idx) { return idx < 210 ? idx : 3000 + (idx - 210); }

static void rawKeep(uint16_t start, const uint8_t* d, size_t len) {
  for (size_t i = 0; i + 1 < len; i += 2) {
    int k = rawIndex(start + i / 2);
    if (k < 0) continue;
    rawRegs[k] = (uint16_t)(d[i] << 8 | d[i + 1]);
    rawAt[k] = millis();
  }
}

void rawJson(JsonObject o) {
  JsonObject r = o["regs"].to<JsonObject>();
  for (int k = 0; k < RAW_N; k++)
    if (rawAt[k]) r[String(rawReg(k))] = rawRegs[k];
  o["scanSkipped"] = scanSkip;
  o["lastScanAgoS"] = lastScanMs ? (millis() - lastScanMs) / 1000 : -1;
}

// One record per minute: epoch (4), then RAW_N words; 0xFFFF where never read. ~560 bytes.
static void rawSnapshot() {
  time_t now = time(nullptr);
  if (now < 1700000000) return;
  static const char* LOG = "/raw.bin";
  static const char* OLD = "/raw.old";
  File f = LittleFS.open(LOG, "a");
  if (!f) return;
  if (f.size() > 100000) {  // ~3 hours per file, two files kept
    f.close();
    LittleFS.remove(OLD);
    LittleFS.rename(LOG, OLD);
    f = LittleFS.open(LOG, "a");
    if (!f) return;
  }
  uint32_t t = (uint32_t)now;
  f.write((const uint8_t*)&t, 4);
  for (int k = 0; k < RAW_N; k++) {
    uint16_t v = rawAt[k] ? rawRegs[k] : 0xFFFF;
    f.write((const uint8_t*)&v, 2);
  }
  f.close();
}

static void pollSerial() {
  static String buf;
  while (Serial.available()) {
    char c = (char)Serial.read();
    if (c == '\n' || c == '\r') {
      handleSerialCommand(buf);
      buf = "";
    } else if (buf.length() < 64) {
      buf += c;
    }
  }
}

// ---- Tuya device credentials
// Saved on the page (NVS "tuya"); otherwise the ones in config.h, but only on the ESP32 they
// were made for (TUYA_OWNER_MAC). Another board flashed with the same build stays off Tuya
// and the page guides its owner through registering their own device.
const char* tuyaOwnerMac();  // web.cpp (from the gitignored tuya_qr.h), nullptr if unknown
static String tyPid, tyId, tySecret, tyHost;
static bool tyFromBuild = false;  // using config.h's device (the one the pairing QR is for)
static int tyLastState = 0;       // PubSubClient state of the last failed connect (5 = wrong ID/secret)

static void tuyaLoadCreds() {
  Preferences p;
  p.begin("tuya", true);
  tyPid = p.getString("pid", "");
  tyId = p.getString("id", "");
  tySecret = p.getString("sec", "");
  tyHost = p.getString("host", "");
  p.end();
  tyFromBuild = false;
  if (!tyId.length() || !tySecret.length()) {
    const char* owner = tuyaOwnerMac();
    bool placeholder = String(TUYA_DEVICE_ID).startsWith("your-") || !strlen(TUYA_DEVICE_ID) ||
                       String(TUYA_DEVICE_SECRET).startsWith("your-") || !strlen(TUYA_DEVICE_SECRET);
    // the chip's Wi-Fi MAC from eFuse: valid at boot, before Wi-Fi has started (WiFi.macAddress() isn't)
    uint8_t m[6] = {0};
    esp_read_mac(m, ESP_MAC_WIFI_STA);
    char mac[18];
    snprintf(mac, sizeof(mac), "%02X:%02X:%02X:%02X:%02X:%02X", m[0], m[1], m[2], m[3], m[4], m[5]);
    bool mine = !owner || String(mac).equalsIgnoreCase(owner);
    if (!placeholder && mine) {
      tyPid = TUYA_PRODUCT_ID;
      tyId = TUYA_DEVICE_ID;
      tySecret = TUYA_DEVICE_SECRET;
      tyHost = TUYA_MQTT_HOST;
      tyFromBuild = true;
    } else {
      tyId = "";
      tySecret = "";
    }
  }
  if (!tyPid.length()) tyPid = TUYA_PRODUCT_ID;
  if (!tyHost.length()) tyHost = TUYA_MQTT_HOST;
  Serial.printf("[TUYA] device %s (%s)\n", tyId.length() ? tyId.c_str() : "not set up",
                tyFromBuild ? "from build" : tyId.length() ? "saved on the page" : "register one on the page");
}

/** For the page: which Tuya device this bridge is, never the secret. */
void tuyaInfo(JsonObject o) {
  o["configured"] = tyId.length() > 0;
  o["saved"] = tyId.length() && !tyFromBuild;  // entered on the page (NVS), not from config.h
  o["productId"] = tyPid;
  o["deviceId"] = tyId;
  o["host"] = tyHost;
  o["online"] = mqtt.connected();
  if (!mqtt.connected() && tyLastState == 5) o["error"] = "Tuya refused the Device ID or Device Secret";
  else if (!mqtt.connected() && tyLastState) o["error"] = String("Tuya connection failed (") + tyLastState + ")";
  o["wifiMac"] = WiFi.macAddress();
}

/** Save the owner's own Tuya device (empty secret keeps the saved one); "forget" goes back to the build's. */
bool tuyaSave(const String& pid, const String& id, const String& secret, const String& host, String& err) {
  Preferences p;
  p.begin("tuya", false);
  if (id == "forget") {
    p.clear();
    p.end();
    prefs.remove("bf1");  // another Tuya device: send it the stored history again
    return true;
  }
  String sec = secret.length() ? secret : p.getString("sec", "");
  if (pid.length() < 8 || id.length() < 8 || sec.length() < 8 || host.indexOf('.') < 0) {
    p.end();
    err = "fill in Product ID, Device ID, Device Secret and server";
    return false;
  }
  p.putString("pid", pid);
  p.putString("id", id);
  p.putString("sec", sec);
  p.putString("host", host);
  p.end();
  prefs.remove("bf1");  // a new Tuya device starts with an empty log: send it the stored history
  return true;
}

static bool tuyaConnect() {
  time_t now = time(nullptr);
  if (now < 1700000000) {
    Serial.println("[TUYA] waiting for NTP time");
    return false;
  }
  String ts = String((uint32_t)now);
  if (!tyId.length()) return false;  // no Tuya device yet: set one up on the page
  String devId = tyId;
  String clientId = "tuyalink_" + devId;
  String user = devId + "|signMethod=hmacSha256,timestamp=" + ts + ",secureMode=1,accessType=1";
  String pass = hmacSha256Hex(tySecret.c_str(),
                              "deviceId=" + devId + ",timestamp=" + ts + ",secureMode=1,accessType=1");

  Serial.printf("[TUYA] connecting to %s:%d ...\n", tyHost.c_str(), TUYA_MQTT_PORT);
  if (!mqtt.connect(clientId.c_str(), user.c_str(), pass.c_str())) {
    tyLastState = mqtt.state();
    Serial.printf("[TUYA] connect failed, state %d\n", tyLastState);
    return false;
  }
  mqtt.subscribe(topicSet.c_str(), 1);
  mqtt.subscribe((topicReport + "_response").c_str(), 0);
  Serial.println("[TUYA] online");
  schedReport = alertReport = bridgeReport = true;
  netOk();
  forceReport = true;
  return true;
}

// Data stopped for 3+ minutes after a working connection and reconnecting keeps failing.
static bool bleAsleep() {
  return !bleConnected && bleEverConnected && millis() - bleLostMs > 180000 && bleFailStreak >= 3;
}

static const char* bleStatus() {
  if (handshakeFailed) return "encryption_handshake_failed";
  if (encryptedSuspected) return "encrypted_or_no_reply";
  if (!bleConnected) return bleAsleep() ? "asleep" : "searching";
  if (bleMode == BleMode::Encrypted) return crypto.isReadyForCommands() ? "ok_encrypted" : "handshake";
  return bleMode == BleMode::Plain ? "ok" : "connecting";
}

static void tuyaReport() {
  long long t = (long long)time(nullptr) * 1000LL;
  JsonDocument doc;
  doc["msgId"] = String(++msgCounter);
  doc["time"] = t;
  JsonObject data = doc["data"].to<JsonObject>();
  auto put = [&](const char* code, auto v) {
    JsonObject o = data[code].to<JsonObject>();
    o["value"] = v;
    o["time"] = t;
  };
  put("ble_connected", (bool)bleConnected);
  put("ble_status", bleStatus());
  put("wifi_rssi", (int)WiFi.RSSI());  // DP 129, dBm (-100..0): Wi-Fi bars in the app
  if (bleConnected && bleClient) put("ble_rssi", bleClient.getRSSI());  // DP 130, dBm
  // Value properties with a Tuya "scale" (decimal places)
  // Clamped to the DP range so the cloud never rejects a report.
  // Ranges from the EB3A spec sheet: solar 12-28 V / 8.5 A, car 12/24 V, AC 350 W turbo.
  auto putScaled = [&](const char* code, float v, int scale, float maxReal) {
    if (v < 0) v = 0;
    if (v > maxReal) v = maxReal;
#if TUYA_VALUE_RAW
    long m = 1;
    for (int i = 0; i < scale; i++) m *= 10;
    put(code, (long)(v * m + 0.5f));
#else
    put(code, v);
#endif
  };
  if (state.valid) {
    char ver[16];
    put("battery_percent", state.batteryPercent);
    put("ac_input_power", state.acInputW);
    put("dc_input_power", state.dcInputW);
    put("ac_output_power", state.acOutputW);
    put("dc_output_power", state.dcOutputW);
    put("ac_output_on", state.acOutputOn);
    put("keep_awake", keepAwake);  // DP 135
    put("switch", state.acOutputOn);  // DP 106 standard "switch": the on/off button in the Smart Life device list = AC output
    put("dc_output_on", state.dcOutputOn);
    eb3a::versionString(state.armVersionRaw, ver, sizeof(ver));
    put("arm_version", (const char*)ver);
    eb3a::versionString(state.dspVersionRaw, ver, sizeof(ver));
    put("dsp_version", (const char*)ver);
  }
  if (state.valid && state.validDetails) {
    float acV = eb3a::acInputVolts(state.acInputVoltageRaw);
    float dcV = eb3a::dcInputVolts(state.dcInputVoltageRaw);
    putScaled("ac_input_voltage", acV, 0, 300.0f);                                 // DP 111
    putScaled("dc_input_voltage", dcV, 1, 40.0f);                                  // DP 112
    putScaled("ac_input_current", eb3a::amps(state.acInputW, acV, 50.0f), 2, 5.0f); // DP 113
    putScaled("dc_input_current", eb3a::amps(state.dcInputW, dcV, 1.0f), 2, 10.0f); // DP 114
  }
  if (state.validControls) {
    if (const char* n = eb3a::ledModeName(state.ledMode)) put("light_mode", n);
    if (const char* n = eb3a::chargingModeName(state.chargingMode)) put("charging_mode", n);
    put("eco_on", state.ecoOn);
    put("power_lifting_on", state.powerLiftingOn);
#if TUYA_UPS_DPS
    if (const char* n = eb3a::ecoShutdownName(state.ecoShutdown)) put("eco_shutdown", n);  // DP 123
#endif
  }
#if TUYA_UPS_DPS
  if (state.valid && state.validDetails) {
    // UPS view: the EB3A switches to battery by itself when grid power drops.
    bool grid = eb3a::gridConnected(state);
    put("grid_connected", grid);                         // DP 122
    put("power_source", grid ? "grid" : "battery");      // DP 121
    put("charge_status", eb3a::chargeStatus(state));     // DP 131: charging / full / grid / battery
    int mins = tracker.minutesRemaining(state.batteryPercent, onBattery(), outputWatts());
    put("time_remaining", mins < 0 ? 0 : mins);           // DP 124, minutes
  }
  if (tracker.hasMeasurement()) {
    put("usable_capacity", (int)(tracker.capacityWh() + 0.5f));   // DP 125, Wh
    put("battery_health", (int)(tracker.healthPercent() + 0.5f)); // DP 126, % of 268.8 Wh
  }
#endif
  extraReport();
  char out[1800];
  size_t n = serializeJson(doc, out, sizeof(out));
  if (mqtt.publish(topicReport.c_str(), (const uint8_t*)out, n, false)) {
    netOk();
    Serial.printf("[TUYA] report: %s\n", out);
  } else {
    Serial.println("[TUYA] publish failed");
    netFail("report");
  }
}

// ---- schedules (DP 133) and alert (DP 132)
static schedule::List sched;
static String schedText;          // canonical text form, see schedule.h
static String schedLast = "";     // last schedule that ran, for the page: "19:30 light low"
struct SchedPending { int8_t index = -1; uint32_t until = 0; };
static SchedPending schedPending[3];
static String alertText = "";     // "" | asleep | high_load | ac_tripped

bool setSchedules(const String& text, const char* from) {
  schedule::List l;
  if (!schedule::parse(std::string(text.c_str()), l)) {
    Serial.printf("[SCHED] rejected list from %s: '%s'\n", from, text.c_str());
    return false;
  }
  sched = l;
  schedule::armFor(sched, bleConnected && state.valid ? (int)state.batteryPercent : -1);
  for (auto& p : schedPending) p.index = -1;  // indexes refer to the old list
  schedText = schedule::format(sched).c_str();
  prefs.putString("sched", schedText);
  schedReport = true;
  Serial.printf("[SCHED] %d schedules saved (from %s): %s\n", sched.n, from, schedText.c_str());
  return true;
}
const String& schedulesText() { return schedText; }

// Sends DP 132 / 133 when they changed (or after reconnecting) as a separate small report.
static void extraReport() {
  static bool serialSent = false;  // the serial arrives with the first EB3A reply: send it once known
  if (!serialSent && state.serialNumber) {
    serialSent = true;
    bridgeReport = true;
  }
  if (bridgeReport) {  // own message: an unknown DP must not take the others down with it
    JsonDocument b;
    b["msgId"] = String(millis()) + "b";
    uint64_t bms = (uint64_t)time(nullptr) * 1000ULL;
    b["time"] = bms;
    b["data"]["bridge_info"]["value"] = bridgeInfo();
    b["data"]["bridge_info"]["time"] = bms;
    if (state.serialNumber) {  // DP 137: the EB3A's serial (register 17), digits only
      b["data"]["serial_number"]["value"] = String((unsigned long long)state.serialNumber);
      b["data"]["serial_number"]["time"] = bms;
    }
    String bo;
    serializeJson(b, bo);
    if (mqtt.publish(topicReport.c_str(), bo.c_str())) bridgeReport = false;
  }
  if (!schedReport && !alertReport) return;
  JsonDocument doc;
  doc["msgId"] = String(millis());
  uint64_t ms = (uint64_t)time(nullptr) * 1000ULL;
  doc["time"] = ms;
  JsonObject data = doc["data"].to<JsonObject>();
  if (schedReport) {
    JsonObject o = data["schedules"].to<JsonObject>();
    o["value"] = schedText;
    o["time"] = ms;
  }
  if (alertReport) {
    JsonObject o = data["alert"].to<JsonObject>();
    o["value"] = alertText.length() ? alertText : String("none");
    o["time"] = ms;
  }
  String out;
  serializeJson(doc, out);
  if (mqtt.publish(topicReport.c_str(), out.c_str())) {
    schedReport = alertReport = false;
    Serial.printf("[TUYA] report: %s\n", out.c_str());
  }
}

// Runs the schedules (see schedule.h). A due entry first checks its battery guard, then waits up to
// 10 minutes for Bluetooth (e.g. the EB3A was briefly out of reach) before it counts as missed.
// Each run's time and result are stored in the entry, so the app can show "last ran 07:00".

static void schedSaveResults() {
  schedText = schedule::format(sched).c_str();
  prefs.putString("sched", schedText);
  schedReport = true;
}

static void schedRemove(int i) {  // countdown timers go away after they ran
  for (int k = i; k + 1 < sched.n; k++) sched.e[k] = sched.e[k + 1];
  sched.n--;
  for (auto& p : schedPending) {
    if (p.index == i) p.index = -1;
    else if (p.index > i) p.index--;
  }
}

static void schedFinish(int i, uint8_t result) {
  schedule::Entry& e = sched.e[i];
  e.lastAt = (uint32_t)time(nullptr);
  e.lastResult = result;
  Serial.printf("[SCHED] %s %s: %s\n", schedule::groupName(e.group), schedule::actionName(e.group, e.action),
                result == schedule::OK ? "done" : result == schedule::LOW_BATTERY ? "skipped, battery low" : "missed");
  if (e.kind == schedule::TIMER) schedRemove(i);
  else if (e.days == 0) e.enabled = false;  // "once": done, stays in the list switched off
  schedSaveResults();
}

static void scheduleTick() {
  static int lastMinute = -1;
  static int lastGrid = -1, lastSolar = -1;
  struct tm t;
  if (!localNow(t)) return;
  int minute = t.tm_hour * 60 + t.tm_min;
  bool fresh = bleConnected && state.valid;
  int grid = fresh ? (eb3a::gridConnected(state) ? 1 : 0) : -1;
  int solar = fresh ? (state.dcInputW >= 10 ? 1 : 0) : -1;
  schedule::Now now{(uint32_t)time(nullptr), (t.tm_wday + 6) % 7, t.tm_hour, t.tm_min,
                    fresh ? (int)state.batteryPercent : -1, grid, lastGrid, solar, lastSolar, minute != lastMinute};
  lastMinute = minute;
  if (grid >= 0) lastGrid = grid;
  if (solar >= 0) lastSolar = solar;

  int fired[schedule::MAX_TOTAL], nFired = 0;
  schedule::tick(sched, now, [&](int i) { fired[nFired++] = i; });
  for (int k = nFired - 1; k >= 0; k--) {  // last first: removing a timer never shifts the rest
    int i = fired[k];
    schedule::Entry& e = sched.e[i];
    if (e.guard && schedule::switchesOn(e) && fresh && state.batteryPercent < e.guard) {
      schedFinish(i, schedule::LOW_BATTERY);
      continue;
    }
    if (e.kind == schedule::TIMER) e.at = 0;  // fire once even if it has to wait for Bluetooth
    schedPending[e.group].index = (int8_t)i;
    schedPending[e.group].until = millis() + 600000UL;
    Serial.printf("[SCHED] due: %s %s\n", schedule::groupName(e.group), schedule::actionName(e.group, e.action));
  }

  for (uint8_t g = 0; g < 3; g++) {
    auto& p = schedPending[g];
    if (p.index < 0 || p.index >= sched.n) {
      p.index = -1;
      continue;
    }
    if (fresh) {
      const schedule::Entry& e = sched.e[p.index];
      webApplySetting(schedule::groupName(g), schedule::actionName(g, e.action));
      char label[40];
      snprintf(label, sizeof(label), "%02d:%02d %s %s", t.tm_hour, t.tm_min, schedule::groupName(g),
               schedule::actionName(g, e.action));
      schedLast = label;
      int i = p.index;
      p.index = -1;
      schedFinish(i, schedule::OK);
    } else if ((int32_t)(millis() - p.until) >= 0) {
      int i = p.index;
      p.index = -1;
      schedFinish(i, schedule::MISSED);
    }
  }
}

// Alerts for the app and page: EB3A asleep, AC above its 600 W rating, or AC switched itself off
// under heavy load (overload trip). "ac_tripped" stays until AC is on again.
// ---- keep awake: with no input and both AC and DC off, the EB3A switches itself off completely
// after about a minute (BLUETTI community, confirmed by the user's test 2026-12-01), and then
// nothing can switch it on again remotely. So on battery the bridge never leaves both off: it
// switches DC + USB back on. Setting "keepawake" on|off (NVS "awake"), on by default.
// ---- stay reachable on the home network: the C6 still reaches Tuya (outgoing) but now and then
// nothing on the network could reach it (no ping, no page) until a restart. Announcing our address
// every 30 s (gratuitous ARP) keeps the router's and access points' tables pointing at us.
static void garpOnTcpip(void*) {
  esp_netif_t* nif = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
  struct netif* n = nif ? (struct netif*)esp_netif_get_netif_impl(nif) : nullptr;
  if (n && netif_is_up(n) && !ip4_addr_isany_val(*netif_ip4_addr(n))) etharp_gratuitous(n);
}
static void announceTick() {
  static uint32_t last = 0;
  if (!wifimgr::staUp() || millis() - last < 30000) return;
  last = millis();
  tcpip_callback(garpOnTcpip, nullptr);
}

static void keepAwakeTick() {
  static uint32_t bothOffSince = 0, lastFixMs = 0;
  bool input = eb3a::gridConnected(state) || state.dcInputW > 0;
  if (!keepAwake || !bleConnected || !state.valid || input || state.acOutputOn || state.dcOutputOn) {
    bothOffSince = 0;
    return;
  }
  if (!bothOffSince) bothOffSince = millis();
  // 15 s grace (a schedule may be switching one off and the other on), then act well inside the minute
  if (millis() - bothOffSince > 15000 && (!lastFixMs || millis() - lastFixMs > 30000)) {
    lastFixMs = millis();
    Serial.println("[AWAKE] on battery with AC and DC off: switching DC + USB on so the EB3A doesn't shut down");
    queueWrite(eb3a::REG_DC_OUTPUT_CTRL, 1);
  }
}

static void alertTick() {
  static bool tripped = false;
  static bool wasOn = false;
  static uint16_t lastW = 0;
  if (bleConnected && state.valid) {
    if (wasOn && !state.acOutputOn && lastW > 500 && millis() - lastAcCmdMs > 60000) {
      tripped = true;
      Serial.printf("[ALERT] AC switched itself off at %u W (overload?)\n", lastW);
    }
    if (state.acOutputOn) tripped = false;
    wasOn = state.acOutputOn;
    lastW = state.acOutputW;
  }
  String a = bleAsleep()                                                   ? "asleep"
             : tripped                                                     ? "ac_tripped"
             : (bleConnected && state.valid && state.acOutputW > 600)      ? "high_load"
                                                                           : "";
  if (a != alertText) {
    Serial.printf("[ALERT] %s\n", a.length() ? a.c_str() : "cleared");
    alertText = a;
    alertReport = true;
  }
}
const String& alertNow() { return alertText; }
const String& scheduleLast() { return schedLast; }

static bool stateChanged(const eb3a::State& a, const eb3a::State& b) {
  auto diff = [](uint16_t x, uint16_t y) { return abs((int)x - (int)y) > 5; };
  return a.valid != b.valid || a.batteryPercent != b.batteryPercent ||
         a.acOutputOn != b.acOutputOn || a.dcOutputOn != b.dcOutputOn ||
         diff(a.acInputW, b.acInputW) || diff(a.dcInputW, b.dcInputW) ||
         diff(a.acOutputW, b.acOutputW) || diff(a.dcOutputW, b.dcOutputW) ||
         a.ledMode != b.ledMode || a.chargingMode != b.chargingMode || a.ecoOn != b.ecoOn ||
         a.powerLiftingOn != b.powerLiftingOn || a.validControls != b.validControls ||
         a.ecoShutdown != b.ecoShutdown || eb3a::gridConnected(a) != eb3a::gridConnected(b) ||
         strcmp(eb3a::chargeStatus(a), eb3a::chargeStatus(b)) != 0;
}

// ====================================================== history + web ====
static uint32_t lastDataMs = 0;  // last time fresh registers arrived from the EB3A

static bool localNow(struct tm& t) {
  time_t now = time(nullptr);
  if (now < 1700000000) return false;  // no NTP time yet
  localtime_r(&now, &t);
  return true;
}

// One record per minute while data is fresh (< 2 min old).
// ---- history chunks for the Tuya panel (DP 127 "history_chunk")
// The panel cannot reach the ESP32, so every 10 minutes the last 10 one-minute records go to the Tuya
// cloud as "YYYYMMDD:" + base64 of the same 16-byte records the dashboard reads. The panel rebuilds the
// dashboard's History and Energy per day charts from the cloud's log of this property.
static history::Record chunkRecs[10];
static uint8_t chunkLen = 0;
static uint32_t chunkDay = 0;
static String chunkPending[6];  // encoded chunks waiting for the MQTT link (oldest first)
static uint8_t chunkPendingLen = 0;

static void chunkFlush() {
  if (!chunkLen) return;
  String v = String(chunkDay) + ":" + base64::encode((const uint8_t*)chunkRecs, sizeof(history::Record) * chunkLen);
  if (chunkPendingLen == 6) {
    for (int i = 1; i < 6; i++) chunkPending[i - 1] = chunkPending[i];
    chunkPendingLen = 5;
  }
  chunkPending[chunkPendingLen++] = v;
  chunkLen = 0;
}

static void chunkAdd(uint32_t day, const history::Record& r) {
  if (chunkLen && day != chunkDay) chunkFlush();
  chunkDay = day;
  chunkRecs[chunkLen++] = r;
  if (chunkLen == 10 || r.minute % 10 == 9) chunkFlush();
}

// ---- network health: the bridge must never stay stuck offline
// Seen once overnight: Wi-Fi still "connected", but every send failed with errno 11 (no buffers) and the
// MQTT client still thought it was connected, so the chunk upload retried ~100x a second and the bridge
// stopped answering (no ping, no page) until it was reset by hand. Now: failed sends back off and drop
// the Tuya link after a few failures, and if nothing reaches Tuya for 15 minutes while Wi-Fi is up the
// ESP32 restarts itself. A task watchdog also restarts it if loop() ever blocks for 2 minutes.
static uint32_t netOkMs = 0;      // last successful Tuya connect or publish
static uint8_t sendFails = 0;     // consecutive failed publishes
static uint32_t sendRetryMs = 0;  // no publishing before this (back-off after a failure)

static void netOk() {
  netOkMs = millis();
  sendFails = 0;
}

static void netFail(const char* what) {
  sendRetryMs = millis() + 5000;
  if (++sendFails >= 5) {
    Serial.printf("[NET] %s failed %u times in a row: dropping the Tuya link\n", what, sendFails);
    sendFails = 0;
    mqtt.disconnect();
    tls.stop();
  }
}

static void chunkPublish() {
  if ((int32_t)(millis() - sendRetryMs) < 0) return;
  while (chunkPendingLen && mqtt.connected()) {
    long long t = (long long)time(nullptr) * 1000LL;
    JsonDocument doc;
    doc["msgId"] = String(++msgCounter);
    doc["time"] = t;
    JsonObject o = doc["data"]["history_chunk"].to<JsonObject>();
    o["value"] = chunkPending[0];
    o["time"] = t;
    char out[700];
    size_t n = serializeJson(doc, out, sizeof(out));
    if (!mqtt.publish(topicReport.c_str(), (const uint8_t*)out, n, false)) {
      netFail("history upload");
      return;
    }
    netOk();
    Serial.printf("[TUYA] history chunk %s\n", chunkPending[0].substring(0, 9).c_str());
    for (int i = 1; i < chunkPendingLen; i++) chunkPending[i - 1] = chunkPending[i];
    chunkPendingLen--;
  }
}

// One-time backfill: send the days already stored on the ESP32 (oldest first) so the panel's history
// starts as full as the dashboard's. Runs slowly in the background, only while no live chunk waits.
// Done once per device (NVS "bf1"); records from after the first boot are sent live by chunkAdd().
static bool bfActive = false;
static uint32_t bfDays[history::KEEP_DAYS + 1];
static size_t bfN = 0, bfIdx = 0, bfPos = 0;
static uint32_t bfToday = 0;
static uint16_t bfMinuteLimit = 0;

static void backfillStart() {
  if (prefs.getBool("bf1", false)) return;
  struct tm t;
  if (!localNow(t)) return;
  bfToday = (uint32_t)(t.tm_year + 1900) * 10000 + (t.tm_mon + 1) * 100 + t.tm_mday;
  bfMinuteLimit = (uint16_t)(t.tm_hour * 60 + t.tm_min);
  bfN = history::listDays(bfDays, history::KEEP_DAYS + 1);  // newest first
  for (size_t i = 0; i < bfN / 2; i++) std::swap(bfDays[i], bfDays[bfN - 1 - i]);
  bfIdx = bfPos = 0;
  bfActive = true;
  Serial.printf("[TUYA] backfilling %u stored days to the history chunks\n", (unsigned)bfN);
}

static void backfillStep() {
  static uint32_t last = 0;
  if (!bfActive || chunkPendingLen || !mqtt.connected() || millis() - last < 1500) return;
  last = millis();
  while (bfIdx < bfN) {
    char path[24];
    history::dayPath(bfDays[bfIdx], path, sizeof(path));
    File f = LittleFS.open(path, "r");
    history::Record recs[10];
    uint8_t n = 0;
    if (f && f.seek(bfPos * sizeof(history::Record))) {
      while (n < 10 && f.read((uint8_t*)&recs[n], sizeof(history::Record)) == sizeof(history::Record)) {
        bfPos++;
        if (bfDays[bfIdx] == bfToday && recs[n].minute >= bfMinuteLimit) { bfPos = 0x7fffffff; break; }
        n++;
      }
    }
    if (f) f.close();
    if (n) {
      chunkPending[chunkPendingLen++] =
          String(bfDays[bfIdx]) + ":" + base64::encode((const uint8_t*)recs, sizeof(history::Record) * n);
      return;
    }
    bfIdx++;  // this day is finished
    bfPos = 0;
  }
  bfActive = false;
  prefs.putBool("bf1", true);
  Serial.println("[TUYA] history backfill done");
}

// ---- is register 16 a charge-cycle counter? (study, 2026-11-24)
// Register 16 (1019 on this EB3A) is in no source. If it counts cycles it should step up by 1 for about
// one battery's worth of energy (~270 Wh) charged. Total energy in and out is kept here (NVS "eb3a":
// whIn/whOut), and /r16.csv gets a line whenever register 16 or 41 changes, and once a day.
static double whIn = 0, whOut = 0;  // since tracking began
static void counterTick() {
  static uint32_t lastMs = 0, lastSaveMs = 0;
  static int lastDay = -1;
  static uint16_t last16 = 0xFFFF, last41 = 0xFFFF;
  uint32_t now = millis();
  if (!lastMs) {
    whIn = prefs.getDouble("whIn", 0);
    whOut = prefs.getDouble("whOut", 0);
    lastMs = lastSaveMs = now;
    return;
  }
  uint32_t dt = now - lastMs;
  lastMs = now;
  if (!state.valid || millis() - lastDataMs > 30000 || dt > 60000) return;  // only with fresh data
  whIn += (state.acInputW + state.dcInputW) * (dt / 3600000.0);
  whOut += (state.acOutputW + state.dcOutputW) * (dt / 3600000.0);
  if (now - lastSaveMs > 600000) {  // every 10 minutes
    lastSaveMs = now;
    prefs.putDouble("whIn", whIn);
    prefs.putDouble("whOut", whOut);
  }
  int k16 = 16, k41 = 41;
  if (!rawAt[k16]) return;
  struct tm t;
  bool haveTime = localNow(t);
  bool changed = rawRegs[k16] != last16 || rawRegs[k41] != last41;
  bool daily = haveTime && t.tm_yday != lastDay;
  if (!changed && !daily) return;
  if (haveTime) lastDay = t.tm_yday;
  bool first = last16 == 0xFFFF;
  last16 = rawRegs[k16];
  last41 = rawRegs[k41];
  File f = LittleFS.open("/r16.csv", "a");
  if (!f) return;
  if (f.size() == 0) f.println("time,reg16,reg41,wh_in_total,wh_out_total,battery_pct,event");
  char line[120];
  snprintf(line, sizeof(line), "%04d-%02d-%02d %02d:%02d,%u,%u,%.0f,%.0f,%u,%s",
           haveTime ? t.tm_year + 1900 : 0, haveTime ? t.tm_mon + 1 : 0, haveTime ? t.tm_mday : 0,
           haveTime ? t.tm_hour : 0, haveTime ? t.tm_min : 0, last16, last41, whIn, whOut,
           state.batteryPercent, first ? "start" : changed ? "changed" : "daily");
  f.println(line);
  f.close();
  Serial.printf("[R16] %s\n", line);
}

static void historyTick() {
  static int lastMinute = -1;
  struct tm t;
  if (!localNow(t)) return;
  int minute = t.tm_hour * 60 + t.tm_min;
  if (minute == lastMinute) return;
  lastMinute = minute;
  if (!state.valid || !lastDataMs || millis() - lastDataMs > 120000) return;

  history::Record r{};
  r.minute = (uint16_t)minute;
  r.soc = (uint8_t)state.batteryPercent;
  r.flags = (eb3a::gridConnected(state) ? history::FLAG_GRID : 0) |
            (state.acOutputOn ? history::FLAG_AC_ON : 0) |
            (state.dcOutputOn ? history::FLAG_DC_ON : 0) | (bleConnected ? history::FLAG_BLE_OK : 0);
  r.acInW = state.acInputW;
  r.dcInW = state.dcInputW;
  r.acOutW = state.acOutputW;
  r.dcOutW = state.dcOutputW;
  r.acInDeciV = (uint16_t)(eb3a::acInputVolts(state.acInputVoltageRaw) * 10.0f + 0.5f);
  r.dcInCentiV = state.dcInputVoltageRaw;
  uint32_t day = (uint32_t)(t.tm_year + 1900) * 10000 + (t.tm_mon + 1) * 100 + t.tm_mday;
  if (!history::append(day, r)) Serial.println("[HIST] write failed");
  chunkAdd(day, r);

  gsheet::Row g;
  g.epoch = (uint32_t)time(nullptr);
  g.soc = r.soc;
  g.grid = r.flags & history::FLAG_GRID;
  g.acOn = state.acOutputOn;
  g.dcOn = state.dcOutputOn;
  g.acInW = r.acInW;
  g.solarW = r.dcInW;
  g.acOutW = r.acOutW;
  g.dcOutW = r.dcOutW;
  g.acInV = r.acInDeciV / 10.0f;
  g.solarV = r.dcInCentiV / 100.0f;
  g.remainingMin = (int16_t)tracker.minutesRemaining(state.batteryPercent, onBattery(), outputWatts());
  gsheet::queue(g);

  if (minute % 10 == 0) {  // Sheet "API" tab: every raw register every 10 minutes
    static uint16_t snap[gsheet::API_REGS];
    for (int k = 0; k < RAW_N && k < gsheet::API_REGS; k++) snap[k] = rawAt[k] ? rawRegs[k] : 0xFFFF;
    gsheet::queueApi(g.epoch, snap, eb3a::chargeStatus(state), whIn, whOut,
                     (uint8_t)tracker.healthPercent(), (uint16_t)(tracker.capacityWh() + 0.5f));
  }
}

static float round2(float v) { return roundf(v * 100.0f) / 100.0f; }

void webFillState(JsonDocument& doc) {
  struct tm t;
  if (localNow(t)) {
    char ts[24];
    strftime(ts, sizeof(ts), "%Y-%m-%d %H:%M:%S", &t);
    doc["time"] = ts;
  }
  doc["valid"] = state.valid;
  doc["ble"] = (bool)bleConnected;
  doc["bleStatus"] = bleStatus();
  doc["tuya"] = mqtt.connected();
  doc["tuyaSetup"] = tyId.length() == 0;  // no Tuya device yet: the page shows how to register one
  doc["heap"] = ESP.getFreeHeap();
  doc["heapBlock"] = ESP.getMaxAllocHeap();
  doc["rssi"] = WiFi.RSSI();
  JsonObject net = doc["net"].to<JsonObject>();
  net["ssid"] = WiFi.SSID();
  net["ip"] = WiFi.localIP().toString();
  net["wifiMac"] = WiFi.macAddress();
  net["wifiRssi"] = WiFi.RSSI();
  net["espBtMac"] = BLE.getAddress().toString();
  JsonObject br = doc["bridge"].to<JsonObject>();
  br["chip"] = ESP.getChipModel();
  br["fw"] = BRIDGE_FW;
  br["ip"] = WiFi.localIP().toString();
  br["matter"] = Matter.isDeviceCommissioned();
  br["statusLed"] = ledEnabled;
  br["keepAwake"] = keepAwake;
  net["eb3aBtMac"] = blePeerMac;
  net["bleName"] = blePeerName;
  net["bleTarget"] = bleTargetMac.length() ? bleTargetMac : String("auto");
  if (bleConnected && bleClient) net["bleRssi"] = bleClient.getRSSI();
  wifimgr::status(net);
  doc["dataAgeS"] = lastDataMs ? (long)((millis() - lastDataMs) / 1000) : -1L;
  if (!state.valid) return;

  float acV = state.validDetails ? eb3a::acInputVolts(state.acInputVoltageRaw) : 0;
  float dcV = state.validDetails ? eb3a::dcInputVolts(state.dcInputVoltageRaw) : 0;
  float packV = eb3a::packVolts(state);
  bool packMeasured = packV > 0;
  if (!packMeasured) packV = eb3a::PACK_NOMINAL_V;
  float inW = (float)state.acInputW + state.dcInputW;
  float outW = outputWatts();
  float netW = inW - outW;  // + charging, - discharging (ignores conversion losses)

  doc["soc"] = state.batteryPercent;
  doc["grid"] = eb3a::gridConnected(state);
  doc["source"] = eb3a::gridConnected(state) ? "grid" : "battery";
  doc["chargeStatus"] = eb3a::chargeStatus(state);
  doc["alert"] = alertText;
  doc["schedules"] = schedText;
  doc["scheduleLast"] = schedLast;

  // measured: W and V; calculated: A = W / V
  JsonObject ac = doc["acIn"].to<JsonObject>();
  ac["w"] = state.acInputW;
  ac["v"] = round2(acV);
  ac["a"] = round2(eb3a::amps(state.acInputW, acV, 50.0f));
  JsonObject pv = doc["solarIn"].to<JsonObject>();
  pv["w"] = state.dcInputW;
  pv["v"] = round2(dcV);
  pv["a"] = round2(eb3a::amps(state.dcInputW, dcV, 1.0f));
  // outputs: W measured, V nominal (estimated), A = W / V (estimated)
  JsonObject aco = doc["acOut"].to<JsonObject>();
  aco["w"] = state.acOutputW;
  aco["v"] = AC_OUTPUT_NOMINAL_V;
  aco["a"] = round2(state.acOutputW / AC_OUTPUT_NOMINAL_V);
  aco["on"] = state.acOutputOn;
  aco["vEstimated"] = true;
  JsonObject dco = doc["dcOut"].to<JsonObject>();
  dco["w"] = state.dcOutputW;
  dco["v"] = DC_OUTPUT_NOMINAL_V;
  dco["a"] = round2(state.dcOutputW / DC_OUTPUT_NOMINAL_V);
  dco["on"] = state.dcOutputOn;
  dco["vEstimated"] = true;
  JsonObject bat = doc["battery"].to<JsonObject>();
  bat["w"] = (int)lroundf(netW);
  bat["v"] = round2(packV);
  bat["vMeasured"] = packMeasured;
  bat["vRaw"] = state.packVoltageRaw;
  bat["a"] = round2(netW / packV);
  int mins = tracker.minutesRemaining(state.batteryPercent, onBattery(), outW);
  bat["minutesRemaining"] = mins;
  float cap = tracker.hasMeasurement() ? tracker.capacityWh() : battery::NOMINAL_WH;
  // time to full while charging (net input > 0)
  bat["minutesToFull"] = netW > 5 ? (int)lroundf(cap * (100 - state.batteryPercent) / 100.0f / netW * 60.0f) : -1;
  if (tracker.hasMeasurement()) {
    bat["capacityWh"] = (int)lroundf(tracker.capacityWh());
    bat["healthPct"] = (int)lroundf(tracker.healthPercent());
  }
  bat["nominalWh"] = battery::NOMINAL_WH;

  JsonObject c = doc["controls"].to<JsonObject>();
  if (state.validControls) {
    c["light"] = eb3a::ledModeName(state.ledMode) ? eb3a::ledModeName(state.ledMode) : "";
    c["charge"] = eb3a::chargingModeName(state.chargingMode) ? eb3a::chargingModeName(state.chargingMode) : "";
    c["eco"] = state.ecoOn;
    c["ecoTimer"] = eb3a::ecoShutdownName(state.ecoShutdown) ? eb3a::ecoShutdownName(state.ecoShutdown) : "";
    c["lifting"] = state.powerLiftingOn;
  }
  char arm[16], dsp[16];
  eb3a::versionString(state.armVersionRaw, arm, sizeof(arm));
  eb3a::versionString(state.dspVersionRaw, dsp, sizeof(dsp));
  doc["fw"]["arm"] = arm;
  doc["fw"]["dsp"] = dsp;
  doc["model"] = state.deviceType;
  char sn[24];
  snprintf(sn, sizeof(sn), "%llu", (unsigned long long)state.serialNumber);  // digits only: the card already says EB3A
  doc["serial"] = sn;
}

// /api/reg: write one register of the EB3A's writable block 3000..3066 (to try unknown ones, e.g.
// 3062). 3060 switches the whole unit off and is refused. Same LAN-only, no-login access as /api/set.
bool webWriteRegister(long reg, long value) {
  if (reg < 3000 || reg > 3066 || reg == eb3a::REG_POWER_OFF || value < 0 || value > 65535) return false;
  Serial.printf("[WEB] raw write reg %ld = %ld\n", reg, value);
  queueWrite((uint16_t)reg, (uint16_t)value);
  return true;
}

bool webApplySetting(const String& key, const String& value) {
  bool on = value == "on" || value == "1" || value == "true";
  bool onOff = on || value == "off" || value == "0" || value == "false";
  if (key == "bleretry") {  // "Try again" on the page's Bluetooth chip
    Serial.println("[BLE] reconnect requested from the page");
    bleRetryNow = true;
    return true;
  }
  if (key == "keepawake" && onOff) {
    keepAwake = on;
    prefs.putBool("awake", on);
    forceReport = true;  // tell the app (DP 135)
    Serial.printf("[AWAKE] keep awake %s\n", on ? "on" : "off");
    return true;
  }
  if (key == "statusled" && onOff) {
    ledEnabled = on;
    prefs.putBool("led", on);
    Serial.printf("[LED] status light %s\n", on ? "on" : "off");
    return true;
  }
  int v = -1;
  uint16_t reg = 0;
  if (key == "ac" && onOff) { v = on; reg = eb3a::REG_AC_OUTPUT_CTRL; }
  else if (key == "dc" && onOff) { v = on; reg = eb3a::REG_DC_OUTPUT_CTRL; }
  else if (key == "eco" && onOff) { v = on; reg = eb3a::REG_ECO_ON; }
  else if (key == "lifting" && onOff) { v = on; reg = eb3a::REG_POWER_LIFTING; }
  else if (key == "light") { v = eb3a::ledModeFromName(value.c_str()); reg = eb3a::REG_LED_MODE; }
  else if (key == "charge") { v = eb3a::chargingModeFromName(value.c_str()); reg = eb3a::REG_CHARGING_MODE; }
  else if (key == "ecoTimer") { v = eb3a::ecoShutdownFromName(value.c_str()); reg = eb3a::REG_ECO_SHUTDOWN; }
  if (v < 0 || !reg) return false;
  Serial.printf("[WEB] %s=%s -> reg %u = %d\n", key.c_str(), value.c_str(), reg, v);
  queueWrite(reg, (uint16_t)v);
  return true;
}

// ============================================================= Matter ====
// Google Home (and other Matter apps) see the EB3A as AC and DC + USB switches, the light as a
// dimmable light (up to 50 % = Low, above = High) and the grid as a contact sensor (closed = grid on).
// Paired over Wi-Fi only (no Bluetooth pairing), so Bluetooth stays with the EB3A link. The pairing
// lives in NVS and survives firmware updates.
static MatterOnOffPlugin matterAc;
static MatterOnOffPlugin matterDc;
static MatterDimmableLight matterLight;
static MatterContactSensor matterGrid;
static bool matterSyncing = false;   // true while we copy the EB3A state into Matter (not a command)

static bool matterCommand(const char* what, uint16_t reg, uint16_t value) {
  if (matterSyncing) return true;
  Serial.printf("[MATTER] %s -> %u\n", what, value);
  queueWrite(reg, value);
  forceReport = true;
  return true;
}

static void matterBegin() {
  matterAc.begin(false);
  matterDc.begin(false);
  matterLight.begin(false, 254);
  matterGrid.begin();
  matterAc.onChange([](bool on) { return matterCommand("AC", eb3a::REG_AC_OUTPUT_CTRL, on ? 1 : 0); });
  matterDc.onChange([](bool on) { return matterCommand("DC + USB", eb3a::REG_DC_OUTPUT_CTRL, on ? 1 : 0); });
  // brightness 0..255: up to half = Low (1), above = High (2); off = 4 (SOS stays in the app)
  matterLight.onChange([](bool on, uint8_t level) { return matterCommand("light", eb3a::REG_LED_MODE, !on ? 4 : level <= 127 ? 1 : 2); });
  Matter.setBLECommissioningEnabled(false);
  Matter.setBLEMemoryReleaseEnabled(false);
  Matter.begin();
  if (Matter.isDeviceCommissioned()) {
    Serial.println("[MATTER] paired");
  } else {
    Serial.printf("[MATTER] not paired. Manual pairing code %s, QR %s\n", Matter.getManualPairingCode().c_str(),
                  Matter.getOnboardingQRCodeUrl().c_str());
  }
}

// Matter keeps its pairing window open for only 15 minutes after a start or a reset; the /matter page
// opens it again (over Wi-Fi / DNS-SD: Bluetooth stays with the EB3A).
static void matterOpenWindowWork(intptr_t) {
  chip::CommissioningWindowManager& mgr = chip::Server::GetInstance().GetCommissioningWindowManager();
  if (mgr.IsCommissioningWindowOpen()) return;
  CHIP_ERROR err = mgr.OpenBasicCommissioningWindow(chip::System::Clock::Seconds32(15 * 60),
                                                    chip::CommissioningWindowAdvertisement::kDnssdOnly);
  Serial.printf("[MATTER] pairing window %s\n", err == CHIP_NO_ERROR ? "open for 15 minutes" : err.AsString());
}

bool matterOpenWindow() {
  if (Matter.isDeviceCommissioned()) return false;
  chip::DeviceLayer::PlatformMgr().ScheduleWork(matterOpenWindowWork, 0);
  return true;
}

void matterInfo(JsonObject o) {
  o["paired"] = Matter.isDeviceCommissioned();
  o["window"] = chip::Server::GetInstance().GetCommissioningWindowManager().IsCommissioningWindowOpen();
  o["fabrics"] = (int)chip::Server::GetInstance().GetFabricTable().FabricCount();
  o["code"] = Matter.getManualPairingCode();
  o["qr"] = Matter.getOnboardingQRCodeUrl();
}

void matterForget() {
  Serial.println("[MATTER] forgetting the pairing (Matter factory reset), restarting");
  Matter.decommission();  // clears only Matter's own storage, then restarts
}

/** Copies the EB3A's live state into the Matter switches (so Google Home shows the real state). */
static void matterSync() {
  if (!state.valid) return;
  matterSyncing = true;
  matterAc.setOnOff(state.acOutputOn);
  matterDc.setOnOff(state.dcOutputOn);
  if (state.validControls && state.ledMode != eb3a::LED_INVALID) {
    bool lit = state.ledMode != 4;
    matterLight.setOnOff(lit);
    if (lit) matterLight.setBrightness(state.ledMode == 1 ? 100 : 254);  // Low ~40 %, High / SOS 100 %
  }
  matterGrid.setContact(eb3a::gridConnected(state));  // closed = grid power on
  matterSyncing = false;
}

// Our Bluetooth stack, started from loop() once Matter's own has shut down (see setup()).
static TaskHandle_t bleGuardTask = nullptr;
static bool bleStarted = false;
static void memLog(const char* when);
static bool bleStart() {
  static uint32_t lastTry = 0;
  static uint8_t tries = 0;
  if (bleStarted) return true;
  if (millis() < 3000 || millis() - lastTry < 2000) return false;
  lastTry = millis();
  BTStatus bs = BLE.begin("");
  if (!bs) {
    if (++tries % 5 == 1) Serial.printf("[BLE] not started yet (%s), Matter's Bluetooth still shutting down?\n", bs.toString());
    if (tries > 60) {  // two minutes: something else is wrong, start afresh
      Serial.println("[BLE] Bluetooth would not start: restarting");
      delay(200);
      ESP.restart();
    }
    return false;
  }
  BLE.setPower(9);
  BLE.setMTU(517);  // encrypted frames do not fit the default 20-byte payload
  BLE.getScan().onComplete(bleListDone);
  bleStarted = true;
  if (bleGuardTask) {
    vTaskDelete(bleGuardTask);
    bleGuardTask = nullptr;
  }
  Serial.printf("[BLE] started after %u s\n", (unsigned)(millis() / 1000));
  memLog("Bluetooth started");
  return true;
}

// ========================================================= status LED ====
// The board's colour LED (GPIO 8) shows how the bridge is doing, dimmed:
//   green = EB3A and Tuya fine   blue = EB3A asleep / being looked for   amber = Tuya offline
//   red blinking = no Wi-Fi      white flash = a command just went to the EB3A
// A steady colour blinks off for a moment every 5 s (heartbeat): if it ever stays solid, the bridge hangs.
// Off with the "statusled off" setting (page, /api/set or serial "statusled off").
static void statusLedTick() {
#ifdef RGB_BUILTIN
  static uint32_t lastMs = 0;
  static uint32_t shown = 0xFFFFFFFF;
  if (millis() - lastMs < 50) return;
  lastMs = millis();
  const uint8_t B = 12;  // brightness of each colour (0-255); dim so it isn't a night light
  uint32_t c;
  if (!ledEnabled) c = 0;
  else if (ledFlashMs && millis() - ledFlashMs < 250) c = (B << 16) | (B << 8) | B;  // white
  else if (!wifimgr::staUp()) c = (millis() / 500) % 2 ? (B << 16) : 0;               // red blink
  else if (!mqtt.connected()) c = (B << 16) | ((B / 2) << 8);                          // amber
  else if (!bleConnected) c = B;                                                        // blue
  else c = B << 8;                                                                      // green
  bool steady = ledEnabled && wifimgr::staUp() && !(ledFlashMs && millis() - ledFlashMs < 250);
  if (steady && millis() % 5000 < 60) c = 0;  // heartbeat blip
  if (c == shown) return;
  shown = c;
  rgbLedWrite(RGB_BUILTIN, (c >> 16) & 0xFF, (c >> 8) & 0xFF, c & 0xFF);
#endif
}

// ============================================================== setup ====
static void memLog(const char* when) {
  Serial.printf("[MEM] %s: free %u KB, largest block %u KB\n", when, ESP.getFreeHeap() / 1024,
                ESP.getMaxAllocHeap() / 1024);
}

void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.println("\nBLUETTI EB3A -> Tuya bridge");

  WiFi.enableIPv6(true);  // Matter runs over IPv6
  wifimgr::begin();  // stored Wi-Fi (changeable on the page), setup hotspot if it can't connect
  configTzTime(TIMEZONE, "pool.ntp.org", "time.google.com");  // epoch stays UTC for Tuya

  tuyaLoadCreds();  // after wifimgr::begin(): the owner check needs the Wi-Fi MAC
  topicReport = String("tylink/") + tyId + "/thing/property/report";
  topicSet = String("tylink/") + tyId + "/thing/property/set";

  // Tuya brokers use a publicly signed certificate (Go Daddy G2 root). For
  // strict verification replace setInsecure() with tls.setCACert(<PEM>).
  tls.setInsecure();
  mqtt.setServer(tyHost.c_str(), TUYA_MQTT_PORT);  // tyHost is never changed after this
  mqtt.setCallback(onMqtt);
  mqtt.setBufferSize(2048);
  mqtt.setKeepAlive(60);

  if (history::begin()) {
    size_t used, total;
    history::usage(used, total);
    Serial.printf("[HIST] storage %u / %u KB used\n", (unsigned)(used / 1024), (unsigned)(total / 1024));
  } else {
    Serial.println("[HIST] storage unavailable, history disabled");
  }

  gsheet::begin();
  prefs.begin("eb3a", false);
  bleTargetMac = prefs.getString("bleMac", BLUETTI_MAC);
  ledEnabled = prefs.getBool("led", true);
  keepAwake = prefs.getBool("awake", true);
  setSchedules(prefs.getString("sched", ""), "flash");
  tracker.restore(prefs.getFloat("capWh", 0), prefs.getUShort("capN", 0), prefs.getFloat("cellWh", 0),
                  prefs.getUShort("cellN", 0));
  if (tracker.hasMeasurement())
    Serial.printf("[BATT] saved usable capacity %.0f Wh (%.0f%%), %u measurements\n",
                  tracker.capacityWh(), tracker.healthPercent(), tracker.measurements());

  notifyQueue = xQueueCreate(8, sizeof(NotifyPacket));

  // Matter starts its own Bluetooth stack (for pairing, not used here) and shuts it down again in the
  // background. Once that stack's "nimble_host" task has gone, the Matter library hands Bluetooth's
  // memory back to the heap for good, and Bluetooth could never start again. A placeholder task of the
  // same name holds that step off until ours runs (bleStart() in loop(), retried until Matter's is gone).
  xTaskCreate([](void*) {
    for (;;) vTaskDelay(portMAX_DELAY);
  }, "nimble_host", 1024, nullptr, 1, &bleGuardTask);
  matterBegin();
  memLog("Matter started");

  // restart if loop() ever blocks for 2 minutes (longest normal step: a Sheet upload, well under that)
  esp_task_wdt_config_t wdt = {.timeout_ms = 120000, .idle_core_mask = 0, .trigger_panic = true};
  if (esp_task_wdt_reconfigure(&wdt) != ESP_OK) esp_task_wdt_init(&wdt);
  esp_task_wdt_add(NULL);
}

// =============================================================== loop ====
// The upload's TLS handshake needs more RAM than is left next to Bluetooth and the Tuya link, so
// both are closed for the few seconds it takes; loop() reconnects them straight after.
void pauseLinksForTls() {
  if (mqtt.connected()) mqtt.disconnect();
  tls.stop();
  if (bleConnected) {
    bleDrop("Google Sheet upload");
    for (int i = 0; i < 40 && bleClient && bleClient.isConnected(); i++) delay(50);
  }
  delay(200);  // let the BLE host free its connection buffers
}

void loop() {
  static uint32_t lastWifiTry = 0, lastMqttTry = 0, lastBleTry = 0;
  static bool wifiWasUp = false;
  static eb3a::State lastSent;

  pollSerial();
  statusLedTick();
  webLoop();
  historyTick();
  counterTick();
  scheduleTick();
  alertTick();
  keepAwakeTick();
  announceTick();
  // free the Tuya TLS session while uploading; the code below reconnects right after
  // The upload's TLS handshake needs more RAM than is left next to Bluetooth and the Tuya link, so
  // both are closed for the few seconds it takes; the code below reconnects them straight after.
  gsheet::loop(pauseLinksForTls);
  wifimgr::loop();
  bool wifiUp = wifimgr::staUp();
  if (wifiUp != wifiWasUp) {
    if (wifiUp) {
      Serial.printf("[WIFI] connected, IP %s\n", WiFi.localIP().toString().c_str());
      Serial.printf("[WEB] dashboard: http://%s/  or  http://eb3a.local/\n",
                    WiFi.localIP().toString().c_str());
    }
    wifiWasUp = wifiUp;
  }
  if (wifiUp || wifimgr::apMode()) webBegin();  // the page also works on the setup hotspot
  if (!wifiUp) {
    (void)lastWifiTry;  // reconnecting is done by wifimgr::loop()
  } else if (!mqtt.connected()) {
    if (lastMqttTry == 0 || millis() - lastMqttTry > 10000) {
      lastMqttTry = millis();
      tuyaConnect();
    }
  } else {
    mqtt.loop();
    if (!bfActive && !prefs.getBool("bf1", false) && time(nullptr) > 1700000000) backfillStart();
    backfillStep();
    chunkPublish();
  }

  if (!bleStart()) {
    // Bluetooth not running yet (see bleStart())
  } else if (!bleConnected) {
    uint32_t wait = (encryptedSuspected || handshakeFailed) ? BLE_RETRY_SLOW_MS : BLE_RETRY_MS;
    if (bleRetryNow || lastBleTry == 0 || millis() - lastBleTry > wait) {
      bleRetryNow = false;
      lastBleTry = millis();
      bleConnect();
    }
  } else {
    blePollOrCommand();
    if (bleProcessRx()) {
      lastDataMs = millis();
      if (state.valid && state.validDetails &&
          tracker.update(millis(), state.batteryPercent, onBattery(), outputWatts(), batteryDrawW())) {
        prefs.putFloat("capWh", tracker.capacityWh());
        prefs.putUShort("capN", tracker.measurements());
        prefs.putFloat("cellWh", tracker.cellWh());
        prefs.putUShort("cellN", tracker.cellMeasurements());
        Serial.printf("[BATT] measured usable capacity %.0f Wh (%.0f%% of 268.8 Wh), %u measurements\n",
                      tracker.capacityWh(), tracker.healthPercent(), tracker.measurements());
        forceReport = true;
      }
      if (stateChanged(state, lastSent)) forceReport = true;
      matterSync();
    }
  }

  // stuck offline with Wi-Fi up (see "network health"): restart rather than stay unreachable.
  // Only when Wi-Fi itself is up; no Wi-Fi is handled by wifimgr (reconnect, then the setup hotspot).
  esp_task_wdt_reset();
  static uint32_t wifiUpSince = 0;
  if (!wifiUp || !tyId.length()) wifiUpSince = 0;
  else if (!wifiUpSince) wifiUpSince = millis();
  if (wifiUpSince && millis() - wifiUpSince > 15UL * 60 * 1000 && millis() - netOkMs > 15UL * 60 * 1000) {
    Serial.println("[NET] nothing has reached Tuya for 15 minutes although Wi-Fi is up: restarting");
    delay(200);
    ESP.restart();
  }

  // Periodic report every TUYA_REPORT_MS; changes go out within ~1 s
  // (well inside the 5 s target) with a 1 s minimum gap between reports.
  if (mqtt.connected() && (int32_t)(millis() - sendRetryMs) >= 0 &&
      ((forceReport && millis() - lastReportMs > 1000) || millis() - lastReportMs > TUYA_REPORT_MS)) {
    tuyaReport();
    lastSent = state;
    lastReportMs = millis();
    forceReport = false;
  }

  delay(10);
}
