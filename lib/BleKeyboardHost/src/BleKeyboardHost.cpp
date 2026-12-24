// FreeInk SDK — BLE HID host implementation.
//
// Pocket Writer port. Keyboard-only NimBLE central. Scan ->
// connect on a dedicated FreeRTOS task -> bond -> set Report
// Protocol -> subscribe to the HID input report -> diff reports into key events.
// Connection runs on its own task so neither the main loop nor the NimBLE host
// task ever blocks on pairing.

#include "BleKeyboardHost.h"

#include <Arduino.h>
#include <BoardConfig.h>
#include <esp_random.h>
#include "KeyboardReports.h"

namespace freeink {

BleKeyboardHost& BleKeyboardHost::getInstance() {
  static BleKeyboardHost instance;
  return instance;
}

}  // namespace freeink

#include <NimBLEDevice.h>
#include <Preferences.h>
#include <freertos/semphr.h>
#ifdef USING_NIMBLE_ARDUINO_HEADERS
#include "nimble/porting/nimble/include/nimble/nimble_port.h"
#else
#include "nimble/nimble_port.h"
#endif

#include <atomic>
#include <cstring>
#include <string>


namespace freeink {
namespace {

constexpr uint16_t kHidService = 0x1812;
constexpr uint16_t kAppearanceKeyboard = 0x03C1;
constexpr uint16_t kCharReport = 0x2A4D;
constexpr uint16_t kCharProtocolMode = 0x2A4E;
constexpr uint16_t kCharBootKbdInput = 0x2A22;
constexpr uint16_t kCharReportMap = 0x2A4B;
constexpr uint16_t kDescReportReference = 0x2908;
KeyboardReports reports;

constexpr uint32_t kReconnectBackoffMs = 4000;
constexpr uint32_t kConnectTimeoutMs = 8000;
constexpr uint32_t kTeardownConnectWaitMs = kConnectTimeoutMs + 500;
constexpr uint32_t kMaxTeardownTimeoutMs = 2000;
constexpr uint32_t kTeardownPollMs = 10;
constexpr size_t kScanDebugPayloadMax = 31;
constexpr uint32_t kStopScanWaitMs = 2000;

portMUX_TYPE g_mux = portMUX_INITIALIZER_UNLOCKED;

NimBLEClient* g_client = nullptr;

// Scans stop on the NimBLE host task. The host task adds each queued advertising
// report to the scan's result list without a lock, so a stop from another task,
// which clears that list, freed a device twice while reports were still arriving
// (Metalio Plus, ESP32-S31, a dozen advertisers nearby). Queued in order with the
// reports, the stop runs after them. g_stopScanQueued: posted and not yet run.
ble_npl_event g_stopScanEvent;
SemaphoreHandle_t g_stopScanDone = nullptr;
std::atomic<bool> g_stopScanQueued{false};

void stopScanEvent(ble_npl_event*) {
  NimBLEDevice::getScan()->stop();
  g_stopScanQueued.store(false);
  xSemaphoreGive(g_stopScanDone);
}

// Stops the scan on the host task and waits for it. Not for the host task itself.
void stopScanOnHostTask() {
  if (g_stopScanDone == nullptr) g_stopScanDone = xSemaphoreCreateBinary();
  if (!g_stopScanQueued.exchange(true)) {
    // A stop that outlived an earlier wait has run by now; drop its late signal.
    xSemaphoreTake(g_stopScanDone, 0);
    ble_npl_event_init(&g_stopScanEvent, stopScanEvent, nullptr);
    ble_npl_eventq_put(nimble_port_get_dflt_eventq(), &g_stopScanEvent);
  }
  if (xSemaphoreTake(g_stopScanDone, pdMS_TO_TICKS(kStopScanWaitMs)) == pdTRUE) {
    // ESP-IDF 6 (S31) takes events from a pool that must be whole again when the stack deinits.
    ble_npl_event_deinit(&g_stopScanEvent);
  }
}

// Connection task: connect() stores a target and notifies it; it runs the
// blocking connect+pair+discover sequence off the main and NimBLE host tasks.
TaskHandle_t g_connTask = nullptr;
volatile bool g_connecting = false;
char g_targetAddr[18] = {0};
uint8_t g_targetType = 0;
bool g_targetTryAltType = false;
// Set by an end() that could not finish; cleared by the one that does.
std::atomic<bool> g_teardownPending{false};
// Held by the one end() that is running. end() is called from more than one task
// (an app may stop the radio from its main loop and from a render task), and its
// teardown (connection task delete, client delete, NimBLEDevice::deinit) is not
// re-entrant: two at once can double-free NimBLE state. A second caller does not
// wait; it gets false, which reads as "still stopping" and is retried like a
// teardown that ran out of time.
std::atomic<bool> g_endBusy{false};
// False while a link attempt or a link exists; set again by NimBLE's disconnect
// callback. NimBLE only lets go of the client once that callback has run.
std::atomic<bool> g_disconnectObserved{true};

uint32_t g_lastReconnectMs = 0;
uint8_t g_reconnectIdx = 0;
// Off once the app calls disconnect(), so a link the user closed stays closed.
// connect() and begin() turn it back on; a link the peer drops leaves it on.
bool g_autoReconnect = true;

// armSelectedPeerReconnect(): while an address is set, auto-reconnect tries only
// that peer, and only while attempts and the window last. Guarded by g_mux.
constexpr uint8_t kSelectedReconnectAttempts = 6;
constexpr uint32_t kSelectedReconnectWindowMs = 120000;
char g_selectedAddr[18] = {0};
uint8_t g_selectedAttemptsLeft = 0;
uint32_t g_selectedStartedMs = 0;

// armBondedReconnect(): while armed, poll() scans and connects to a bond heard
// advertising, and only within the window from arming or from the last drop.
// Guarded by g_mux.
constexpr uint32_t kPriorityWaitMs = 3000;
constexpr uint32_t kBondedScanMs = 5000;
bool g_bondedArmed = false;
uint32_t g_bondedStartedMs = 0;
PickPolicy g_pickPolicy = PickPolicy::First;
char g_priorityAddr[18] = {0};
char g_candidateAddr[18] = {0};
uint8_t g_candidateType = 0;
uint32_t g_candidateFirstMs = 0;
bool g_candidateReady = false;
// A bond whose link came up and then failed this many times in a row is not picked
// again until the window reopens, once another bond has been heard, so it cannot
// starve a remote that works. With no other bond around it keeps its turns.
constexpr uint8_t kBondedFailLimit = 2;
char g_failedAddr[18] = {0};
uint8_t g_failedCount = 0;
bool g_otherBondHeard = false;
// The connect being made got a link before it failed (service, pairing or HID setup).
// A connect timeout does not count: the remote may only be waking. Connection task only.
bool g_failedAfterLink = false;

// Caller holds g_mux.
void clearCandidateLocked() {
  g_candidateAddr[0] = '\0';
  g_candidateReady = false;
}

// Caller holds g_mux. A new scan window: every bond gets its turns again.
void openBondedWindowLocked() {
  g_bondedStartedMs = millis();
  g_failedAddr[0] = '\0';
  g_failedCount = 0;
  g_otherBondHeard = false;
}

// Caller holds g_mux.
void cancelBondedLocked() {
  g_bondedArmed = false;
  g_priorityAddr[0] = '\0';
  clearCandidateLocked();
}

// Caller holds g_mux.
void clearReconnectPlansLocked() {
  g_selectedAddr[0] = '\0';
  g_selectedAttemptsLeft = 0;
  cancelBondedLocked();
}

BleKeyboardHost& self() { return BleKeyboardHost::getInstance(); }

// The client can be deleted: its disconnect callback ran and NimBLE reports it
// DISCONNECTED. deleteClient() on a CONNECTED or DISCONNECTING client only
// defers the delete, and a deinit() after that leaks NimBLE's client slot.
bool clientReleased() {
  return g_disconnectObserved.load() && NimBLEDevice::getDisconnectedClient() == g_client;
}

#ifndef FREEINK_BLE_HID_SCAN_DEBUG
#ifdef FREEINK_BLE_KEYBOARD_SCAN_DEBUG
#define FREEINK_BLE_HID_SCAN_DEBUG FREEINK_BLE_KEYBOARD_SCAN_DEBUG
#else
#define FREEINK_BLE_HID_SCAN_DEBUG 0
#endif
#endif

#if FREEINK_BLE_HID_SCAN_DEBUG
void printPayloadHex(const NimBLEAdvertisedDevice* dev) {
  if (!dev) return;
  const std::vector<uint8_t>& payload = dev->getPayload();
  const size_t n = payload.size() < kScanDebugPayloadMax ? payload.size() : kScanDebugPayloadMax;
  Serial.print("  payload=");
  for (size_t i = 0; i < n; ++i) {
    if (payload[i] < 0x10) Serial.print('0');
    Serial.printf("%x", payload[i]);
  }
  if (payload.size() > n) Serial.print("...");
}
#endif

void onHidNotify(NimBLERemoteCharacteristic*, uint8_t* data, size_t len, bool) {
  self().onReportIngest(data, len);
}

bool setupHid(NimBLEClient* client) {
  NimBLERemoteService* hid = client->getService(NimBLEUUID(kHidService));
  if (!hid) return false;

  auto* proto = hid->getCharacteristic(NimBLEUUID(kCharProtocolMode));
  auto protocol = [proto](uint8_t mode) {
    return !proto || proto->writeValue(&mode, 1, !proto->canWriteNoResponse());
  };
  protocol(1);
  KeyboardMap map;
  if (auto* rmap = hid->getCharacteristic(NimBLEUUID(kCharReportMap)); rmap && rmap->canRead()) {
    const auto value = rmap->readValue();
    map.read(value.data(), value.size());
  }
  bool subscribed = false;
  const std::vector<NimBLERemoteCharacteristic*>& chars = hid->getCharacteristics(true);
  for (NimBLERemoteCharacteristic* c : chars) {
    if (!c) continue;
    if (c->getUUID() != NimBLEUUID(kCharReport) || !c->canNotify()) continue;
    // Report Reference descriptor (0x2908): byte[0] is the report id, byte[1] the
    // report type (1 = Input).
    if (auto* ref = c->getDescriptor(NimBLEUUID(kDescReportReference))) {
      auto value = ref->readValue();
      if (value.size() >= 2 && (value[1] != 1 || !map.accepts(value[0]))) continue;
    }
    if (c->subscribe(true, onHidNotify)) subscribed = true;
  }
  if (!subscribed) {
    auto* boot = hid->getCharacteristic(NimBLEUUID(kCharBootKbdInput));
    if (boot && boot->canNotify() && protocol(0)) subscribed = boot->subscribe(true, onHidNotify);
  }
  return subscribed;
}

bool hasHidService(NimBLEClient* client) {
  if (!client) return false;
  const NimBLEUUID hid(kHidService);
  if (client->getService(hid)) return true;
  // Some peripherals (Flic) return nothing for a search for one service UUID (ATT
  // Find By Type Value). Android and BlueZ list every service instead; do that too.
  // setupHid's getService() then finds HID in that list.
  for (const NimBLERemoteService* svc : client->getServices(true)) {
    if (svc->getUUID() == hid) return true;
  }
  return false;
}

// Ends an in-flight connection attempt at whatever stage it has reached.
// cancelConnect() stops only the GAP connect. Once the link is up the worker
// waits inside NimBLE for pairing or GATT discovery, and only a disconnect ends
// that wait. Deleting the worker there leaves NimBLE holding its task handle.
void cancelPendingConnect() {
  if (!g_client) return;
  g_client->cancelConnect();
  if (g_client->isConnected()) g_client->disconnect();
}

// Ends the attempt the connection task is making and waits, at most kTeardownConnectWaitMs, until
// the task is idle and NimBLE has released the client: an attempt ended after its link came up
// leaves the client disconnecting, and NimBLE refuses to connect it until then. True when it may
// dial again.
bool stopConnectInFlight() {
  const uint32_t waitStart = millis();
  while ((g_connecting || !clientReleased()) && millis() - waitStart < kTeardownConnectWaitMs) {
    cancelPendingConnect();
    vTaskDelay(pdMS_TO_TICKS(20));
  }
  return !g_connecting && clientReleased();
}

void doConnect(const char* addrStr, uint8_t type) {
  g_failedAfterLink = false;
  if (!g_client) {
    self().onConnectFailed("BLE client unavailable");
    return;
  }
  stopScanOnHostTask();
  NimBLEAddress addr(std::string(addrStr), type);
  g_disconnectObserved.store(false);
  if (!g_client->connect(addr)) {
    g_disconnectObserved.store(true);
#if FREEINK_BLE_HID_SCAN_DEBUG
    Serial.printf("[BleHid] connect failed: %s type=%u err=%d\n", addrStr, type, g_client->getLastError());
#endif
    if (!g_targetTryAltType) {
      self().onConnectFailed(g_client->getLastError() == BLE_HS_ETIMEOUT ? "Connect timeout" : "Connection failed");
      return;
    }
    type = type == 0 ? 1 : 0;
#if FREEINK_BLE_HID_SCAN_DEBUG
    Serial.printf("[BleHid] retry connect: %s type=%u\n", addrStr, type);
#endif
    addr = NimBLEAddress(std::string(addrStr), type);
    g_disconnectObserved.store(false);
    if (!g_client->connect(addr)) {
      g_disconnectObserved.store(true);
#if FREEINK_BLE_HID_SCAN_DEBUG
      Serial.printf("[BleHid] connect failed: %s type=%u err=%d\n", addrStr, type, g_client->getLastError());
#endif
      self().onConnectFailed(g_client->getLastError() == BLE_HS_ETIMEOUT ? "Connect timeout" : "Connection failed");
      return;
    }
  }
  g_failedAfterLink = true;  // the link is up: a failure from here counts toward the skip
  if (!hasHidService(g_client)) {
#if FREEINK_BLE_HID_SCAN_DEBUG
    Serial.printf("[BleHid] no HID service: %s\n", addrStr);
#endif
    g_client->disconnect();
    self().onConnectFailed("Not a HID device");
    return;
  }
  if (!g_client->secureConnection() || !g_client->getConnInfo().isEncrypted() ||
      !g_client->getConnInfo().isAuthenticated()) {
#if FREEINK_BLE_HID_SCAN_DEBUG
    Serial.printf("[BleHid] security failed: %s err=%d\n", addrStr, g_client->getLastError());
#endif
    g_client->disconnect();
    self().onConnectFailed("Pairing failed");
    return;
  }
  if (!setupHid(g_client)) {
#if FREEINK_BLE_HID_SCAN_DEBUG
    Serial.printf("[BleHid] HID setup failed: %s\n", addrStr);
#endif
    g_client->disconnect();
    self().onConnectFailed("No HID input report");
    return;
  }
  self().onLinkUp(addrStr, nullptr, type);  // name resolved from scan/bond lists
}

void connTaskFn(void*) {
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    doConnect(g_targetAddr, g_targetType);
    g_connecting = false;
  }
}

class ScanCB : public NimBLEScanCallbacks {
  void onResult(const NimBLEAdvertisedDevice* dev) override {
    if (!dev) return;
    // Store named/HID advertisers by default; optionally keep anonymous
    // non-HID probe candidates during bring-up. HID is still validated at
    // connect time. The name falls back to the address. Keep the callback cheap
    // so heavy logging can't choke the C3's advertisement-report queue.
    const std::string a = dev->getAddress().toString();
    // A bonded-reconnect scan only asks whether a bond advertises: skip the name work.
    portENTER_CRITICAL(&g_mux);
    const bool bondedScan = g_bondedArmed;
    portEXIT_CRITICAL(&g_mux);
    if (bondedScan) {
      self().onScanResultIngest(a.c_str(), nullptr, 0, dev->getAddress().getType(), false, dev->isConnectable());
      return;
    }
    const bool named = dev->haveName();
    const std::string nm = named ? dev->getName() : a;
    const uint8_t type = dev->getAddress().getType();
    const int rssi = dev->getRSSI();
    const uint16_t appearance = dev->haveAppearance() ? dev->getAppearance() : 0;
    const bool keyboardAppearance = appearance == kAppearanceKeyboard;
    const bool connectable = dev->isConnectable();
    const bool hid = dev->isAdvertisingService(NimBLEUUID(kHidService)) || keyboardAppearance;
#if FREEINK_BLE_HID_SCAN_DEBUG
    if (named || hid || connectable) {
      Serial.printf("[BLE adv] %s  name='%s'  rssi=%d  hid=%d  app=0x%04x  conn=%d  addrType=%u",
                    a.c_str(), nm.c_str(), rssi, hid ? 1 : 0, appearance, connectable ? 1 : 0, type);
#if CONFIG_BT_NIMBLE_EXT_ADV
      Serial.printf("  legacy=%d  advType=0x%02x  data=%u  phy=%u/%u  len=%u", dev->isLegacyAdvertisement() ? 1 : 0,
                    dev->getAdvType(), dev->getDataStatus(), dev->getPrimaryPhy(), dev->getSecondaryPhy(),
                    dev->getAdvLength());
#else
      Serial.printf("  advType=0x%02x  len=%u", dev->getAdvType(), dev->getAdvLength());
#endif
      printPayloadHex(dev);
      Serial.println();
    }
#endif
    self().onScanResultIngest(a.c_str(), nm.c_str(), rssi, type, hid, connectable);
  }
};

class ClientCB : public NimBLEClientCallbacks {
  void onDisconnect(NimBLEClient*, int) override {
    g_disconnectObserved.store(true);
    self().onLinkDown();
  }
  uint32_t onPassKeyDisplay(NimBLEConnInfo&) override {
    const uint32_t passkey = esp_random() % 1000000;
    self().onPairingPasskey(passkey);
    return passkey;
  }
  void onPassKeyEntry(NimBLEConnInfo&) override {
    // The X4 displays a code. It does not accept one from a peripheral.
    if (g_client) g_client->disconnect();
  }
  void onConfirmPasskey(NimBLEConnInfo& info, uint32_t) override {
    NimBLEDevice::injectConfirmPasskey(info, false);
  }
  // Reject peripheral connection-parameter updates — some keyboards request one
  // on the first keypress and drop the link if it's negotiated.
  bool onConnParamsUpdateRequest(NimBLEClient*, const ble_gap_upd_params*) override { return false; }
};

ScanCB g_scanCb;
ClientCB g_clientCb;

}  // namespace

// --- Lifecycle ---------------------------------------------------------------
bool BleKeyboardHost::begin(const char* hostName) {
  if (begun_) return true;
  // An unfinished end() left the connection task, the client or the stack in
  // place: re-initializing now would pull NimBLE out from under them.
  if (g_teardownPending.load()) return false;
  g_autoReconnect = true;
  portENTER_CRITICAL(&g_mux);
  clearReconnectPlansLocked();
  portEXIT_CRITICAL(&g_mux);

#if FREEINK_BLE_HID_SCAN_DEBUG
  Serial.printf("[BleHid] begin: host='%s' bonds=%u\n", hostName ? hostName : "FreeInk", bondCount_);
#endif

  // Self-heal a partial teardown: if NimBLE still reports initialized (a previous
  // deinit raced and didn't complete), NimBLEDevice::init() would no-op and hand back
  // a dead stack. Force a clean deinit first so the init below actually runs.
  if (NimBLEDevice::isInitialized()) {
#if FREEINK_BLE_HID_SCAN_DEBUG
    Serial.println("[BleHid] begin: NimBLE was already initialized; forcing deinit");
#endif
    NimBLEDevice::deinit(true);
    vTaskDelay(pdMS_TO_TICKS(20));
  }

  loadBonds();
#if FREEINK_BLE_HID_SCAN_DEBUG
  Serial.printf("[BleHid] begin: loaded bonds=%u\n", bondCount_);
#endif
  if (!NimBLEDevice::init(hostName ? hostName : "FreeInk")) {
    Serial.println("[BleHid] begin: NimBLEDevice::init() failed");
    return false;
  }

  NimBLEDevice::setMTU(23);
  NimBLEDevice::setSecurityAuth(true, true, true);
  NimBLEDevice::setSecurityIOCap(BLE_HS_IO_DISPLAY_ONLY);
  // NimBLE-Arduino 2.5.1 uses this sentinel to INVOKE onPassKeyDisplay.
  // The callback above supplies a new random passkey for each pairing.
  NimBLEDevice::setSecurityPasskey(123456);
  NimBLEDevice::setSecurityInitKey(BLE_SM_PAIR_KEY_DIST_ENC);
  NimBLEDevice::setSecurityRespKey(BLE_SM_PAIR_KEY_DIST_ENC);

  NimBLEScan* scan = NimBLEDevice::getScan();
  // wantDuplicates = true: DON'T filter duplicates. A device's name/HID often
  // rides in the scan response (a separate PDU after the first advertisement);
  // with duplicate filtering on, the C3 controller drops that follow-up, so the
  // device shows up nameless or not at all. This (plus the windowed interval
  // below and the no-filter onResult) keeps scan response and extended adv data.
  scan->setScanCallbacks(&g_scanCb, true);
  // onResult() copies what the UI needs into devices_, and nothing reads NimBLE's
  // own result list. Callback-only mode frees each advertiser once it has been
  // reported instead of keeping every one heard on the heap until the next scan.
  scan->setMaxResults(0);
  scan->setActiveScan(true);  // send scan requests -> receive scan responses (names)
  // CONTINUOUS listening (window == interval, 100% duty; values are ms).
  // Extended advertising splits data into an AUX packet on a secondary
  // channel that the controller must catch at a precise moment after the primary
  // — if the scan window is closed when it lands, the name/HID UUID is lost. A
  // windowed (low-duty) scan is fine for legacy keyboards but starves AUX
  // reception, which is the only data this keyboard exposes. Duplicate filtering
  // is OFF (above) so the AUX packet (same address as the primary) isn't dropped.
  scan->setInterval(160);
  scan->setWindow(160);
#if CONFIG_BT_NIMBLE_EXT_ADV
  // Some BLE 5.x peripherals advertise on LE Coded. Scan both PHYs so the pairing
  // UI sees the same devices a desktop Bluetooth stack reports.
  scan->setPhy(NimBLEScan::SCAN_ALL);
#endif

  g_client = NimBLEDevice::createClient();
  if (!g_client) {
    // NimBLE can refuse a new client if a previous one wasn't reclaimed (e.g. rapid
    // deinit/init cycles). Don't dereference null — unwind cleanly so a later begin()
    // can retry from a clean state.
    Serial.println("[BleHid] begin: createClient() returned null");
    NimBLEDevice::deinit(true);
    return false;
  }
  g_client->setConnectTimeout(kConnectTimeoutMs);
  // Widen the link supervision timeout. The host runs on a single RISC-V core and
  // some operations block it for several seconds (e.g. the reader rebuilding a whole
  // chapter to reach its last page on a backward page turn across a section boundary).
  // NimBLE's default supervision timeout is only 2.56s, so those long renders overrun
  // it and the controller drops the link — the peripheral then fails to re-encrypt on
  // auto-reconnect (HCI 0x08 "Connection Timeout" -> BLE_HS err 520). Request a low
  // interval for keypress responsiveness with an 8s supervision timeout (units:
  // interval 1.25ms, timeout 10ms) so a slow page render can't sever the connection.
  // Peripheral-initiated updates are still rejected (see onConnParamsUpdateRequest), so
  // these host-chosen params hold for the life of the link.
  g_client->setConnectionParams(/*minInterval=*/12, /*maxInterval=*/24, /*latency=*/0, /*timeout=*/800);
  g_client->setClientCallbacks(&g_clientCb, false);

  if (xTaskCreate(connTaskFn, "ble-conn", 4096, nullptr, 3, &g_connTask) != pdPASS) {
    Serial.println("[BleHid] begin: connection task allocation failed (4096-byte stack)");
    g_connTask = nullptr;
    NimBLEDevice::deleteClient(g_client);
    g_client = nullptr;
    NimBLEDevice::deinit(true);
    return false;
  }
  begun_ = true;
#if FREEINK_BLE_HID_SCAN_DEBUG
  Serial.println("[BleHid] begin: ok");
#endif
  return true;
}

bool BleKeyboardHost::end(uint32_t timeoutMs) {
  if (g_endBusy.exchange(true)) return false;
  struct EndBusyRelease {
    ~EndBusyRelease() { g_endBusy.store(false); }
  } endBusyRelease;
  // Read under g_endBusy: no other end() can be between its begun_ and
  // g_teardownPending writes, so "both false" really means stopped.
  if (!begun_ && !g_teardownPending.load()) return true;
  const uint32_t budgetMs = timeoutMs > kMaxTeardownTimeoutMs ? kMaxTeardownTimeoutMs : timeoutMs;
  const uint32_t startMs = millis();
  portENTER_CRITICAL(&g_mux);
  clearReconnectPlansLocked();
  portEXIT_CRITICAL(&g_mux);
  if (begun_) {
    // Stopping before not-running: an observer of isRunning()/isStopping() never
    // sees both false while the stack is still up.
    g_teardownPending.store(true);
    begun_ = false;
    NimBLEScan* scan = NimBLEDevice::getScan();
    if (scan && scan->isScanning()) stopScanOnHostTask();
  }

  // If the connection task is inside a connect, pairing or GATT wait, do not
  // delete it or deinit NimBLE under it: killing it there leaves NimBLE holding a
  // dead task and can crash on Bluetooth-off, sleep, or the next begin(). Cancel
  // on every pass: the task can bring the link up after the first cancel.
  while (g_connecting) {
    cancelPendingConnect();
    if (millis() - startMs >= budgetMs) return false;
    vTaskDelay(pdMS_TO_TICKS(kTeardownPollMs));
  }
  if (g_connTask) {
    vTaskDelete(g_connTask);
    g_connTask = nullptr;
  }

  // Close the link and delete the client BEFORE deinit. NimBLE keeps a fixed-size
  // client array that survives deinit/init, and deleteClient() only DEFERS the
  // delete while the client is CONNECTED/DISCONNECTING. deinit() would then tear
  // the host down before that deferred delete runs, the slot leaks, and the next
  // begin()'s createClient() returns null for good.
  if (g_client) {
    while (!clientReleased()) {
      if (g_client->isConnected()) g_client->disconnect();
      if (millis() - startMs >= budgetMs) return false;
      vTaskDelay(pdMS_TO_TICKS(kTeardownPollMs));
    }
    NimBLEDevice::deleteClient(g_client);
    g_client = nullptr;
  }

  // A scan stop that outlived stopScan()'s wait still holds its event: give it back
  // before the stack checks its event pool (ESP-IDF 6 asserts on one left out).
  if (!g_stopScanQueued.load()) ble_npl_event_deinit(&g_stopScanEvent);

  // Free the NimBLE host + BT controller memory back to the heap. Bonds live in
  // NVS and survive this. A deinit that did not complete is retried by the next
  // end(), so the next begin() never inherits a half-initialized stack.
  NimBLEDevice::deinit(true);
  if (NimBLEDevice::isInitialized()) return false;
  portENTER_CRITICAL(&g_mux);
  connected_ = false;
  connecting_ = false;
  scanning_ = false;
  deviceCount_ = 0;
  reports = {};
  pairingPasskeyReady_ = false;
  connectFailed_ = false;
  clearReconnectPlansLocked();
  portEXIT_CRITICAL(&g_mux);
  connAddr_[0] = '\0';
  g_teardownPending.store(false);
  return true;
}

bool BleKeyboardHost::isStopping() const { return g_teardownPending.load(); }

void BleKeyboardHost::poll() {
  if (!begun_) return;

  // Reflect the live scanner state.
  scanning_ = NimBLEDevice::getScan()->isScanning();

  // Auto-reconnect to a bonded HID peripheral: the selected one while a plan is
  // armed (never another bond), otherwise each bond in turn.
  char selected[sizeof(g_selectedAddr)] = {0};
  portENTER_CRITICAL(&g_mux);
  const bool planArmed = g_selectedAddr[0] != '\0';
  if (planArmed && g_selectedAttemptsLeft > 0 && millis() - g_selectedStartedMs < kSelectedReconnectWindowMs &&
      millis() - g_lastReconnectMs >= kReconnectBackoffMs && !connected_ && !g_connecting && !scanning_) {
    memcpy(selected, g_selectedAddr, sizeof(selected));
    --g_selectedAttemptsLeft;
  }
  portEXIT_CRITICAL(&g_mux);

  // Bonded pick: scan, and connect to the bond heard advertising.
  char picked[sizeof(g_candidateAddr)] = {0};
  bool scanForBonds = false;
  portENTER_CRITICAL(&g_mux);
  const bool bondedArmed = g_bondedArmed;
  if (bondedArmed && !connected_ && !g_connecting) {
    const uint32_t now = millis();
    if (g_candidateAddr[0] && (g_candidateReady || now - g_candidateFirstMs >= kPriorityWaitMs)) {
      g_candidateReady = true;
      if (now - g_lastReconnectMs >= kReconnectBackoffMs) memcpy(picked, g_candidateAddr, sizeof(picked));
    }
    scanForBonds = !picked[0] && !scanning_ && now - g_bondedStartedMs < kSelectedReconnectWindowMs;
  }
  portEXIT_CRITICAL(&g_mux);
  if (picked[0]) {
    stopScan();
    connectInternal(picked, /*explicitRequest=*/false);
  } else if (scanForBonds && begun_ && clientReleased()) {  // end() may run on another task
    NimBLEScan* scan = NimBLEDevice::getScan();
    // Passive: an active scan holds a scannable bond's report until its scan response.
    scan->setActiveScan(false);
    scan->setDuplicateFilter(1);  // one report per advertiser and 5 s scan
    scan->start(kBondedScanMs, false, true);
    scanning_ = scan->isScanning();
  }

  if (selected[0]) {
    connectInternal(selected, /*explicitRequest=*/false);
  } else if (!planArmed && !bondedArmed && g_autoReconnect && !connected_ && !g_connecting && !scanning_ &&
             bondCount_ > 0) {
    const uint32_t now = millis();
    if (now - g_lastReconnectMs > kReconnectBackoffMs) {
      g_lastReconnectMs = now;
      g_reconnectIdx = static_cast<uint8_t>(g_reconnectIdx % bondCount_);
      connect(bonds_[g_reconnectIdx].addr);
      g_reconnectIdx++;
    }
  }
}

// --- Discovery ---------------------------------------------------------------
void BleKeyboardHost::startScan(uint32_t ms) {
  if (!begun_) {
#if FREEINK_BLE_HID_SCAN_DEBUG
    Serial.println("[BleHid] scan start ignored: host not begun");
#endif
    return;
  }
  if (g_connecting && g_client) {
#if FREEINK_BLE_HID_SCAN_DEBUG
    Serial.println("[BleHid] scan start: cancelling pending reconnect");
#endif
    const uint32_t waitStart = millis();
    while (g_connecting && millis() - waitStart < kTeardownConnectWaitMs) {
      cancelPendingConnect();
      vTaskDelay(pdMS_TO_TICKS(20));
    }
  }
  portENTER_CRITICAL(&g_mux);
  cancelBondedLocked();  // a scan the app starts is a pairing scan
  deviceCount_ = 0;
  portEXIT_CRITICAL(&g_mux);
  NimBLEScan* scan = NimBLEDevice::getScan();
  scan->clearResults();
  scan->setActiveScan(true);    // names ride in scan responses
  scan->setDuplicateFilter(0);  // and in later reports of the same advertiser
#if FREEINK_BLE_HID_SCAN_DEBUG
  Serial.printf("[BleHid] scan start: active, continuous, %lu ms wasScanning=%d\n", static_cast<unsigned long>(ms),
                scan->isScanning() ? 1 : 0);
#endif
  const bool started = scan->start(ms, false, true);
  scanning_ = scan->isScanning();
#if FREEINK_BLE_HID_SCAN_DEBUG
  Serial.printf("[BleHid] scan start result: started=%d scanning=%d\n", started ? 1 : 0, scanning_ ? 1 : 0);
#endif
}

void BleKeyboardHost::stopScan() {
  if (!begun_) return;
#if FREEINK_BLE_HID_SCAN_DEBUG
  Serial.printf("[BleHid] scan stop: wasScanning=%d devices=%u\n", NimBLEDevice::getScan()->isScanning() ? 1 : 0,
                deviceCount_);
#endif
  stopScanOnHostTask();
  scanning_ = false;
}

const DiscoveredDevice& BleKeyboardHost::device(uint8_t i) const {
  static const DiscoveredDevice kEmpty{};
  return i < deviceCount_ ? devices_[i] : kEmpty;
}

void BleKeyboardHost::releaseScanResults() {
  if (begun_) NimBLEDevice::getScan()->clearResults();
  portENTER_CRITICAL(&g_mux);
  deviceCount_ = 0;
  portEXIT_CRITICAL(&g_mux);
}

// --- Connection --------------------------------------------------------------
bool BleKeyboardHost::connect(const char* addr) { return connectInternal(addr, /*explicitRequest=*/true); }

bool BleKeyboardHost::armSelectedPeerReconnect(const char* addr) {
  if (!addr || strnlen(addr, sizeof(g_selectedAddr)) != sizeof(g_selectedAddr) - 1) return false;
  if (!begun_ || !g_connTask || connected_ || g_connecting) return false;
  bool bonded = false;
  for (uint8_t i = 0; i < bondCount_; ++i) {
    if (strncmp(bonds_[i].addr, addr, sizeof(bonds_[i].addr)) == 0) bonded = true;
  }
  if (!bonded) return false;
  // The bonded pick's own scan does not refuse the plan: it gives way. The app's scan does.
  portENTER_CRITICAL(&g_mux);
  const bool bondedScan = g_bondedArmed;
  cancelBondedLocked();
  portEXIT_CRITICAL(&g_mux);
  if (bondedScan) stopScan();
  if (scanning_) return false;
  portENTER_CRITICAL(&g_mux);
  const bool armed = g_selectedAddr[0] == '\0';
  if (armed) {
    cancelBondedLocked();
    memcpy(g_selectedAddr, addr, sizeof(g_selectedAddr));
    g_selectedAttemptsLeft = kSelectedReconnectAttempts;
    g_selectedStartedMs = millis();
    g_lastReconnectMs = g_selectedStartedMs - kReconnectBackoffMs;  // the first poll tries at once
  }
  portEXIT_CRITICAL(&g_mux);
  return armed;
}

bool BleKeyboardHost::armBondedReconnect(const PickPolicy policy, const char* priorityAddr) {
  if (!begun_ || !g_connTask) return false;
  portENTER_CRITICAL(&g_mux);
  bool bondedPriority = false;
  for (uint8_t i = 0; policy == PickPolicy::Priority && priorityAddr && i < bondCount_; ++i) {
    if (strncmp(bonds_[i].addr, priorityAddr, sizeof(bonds_[i].addr)) == 0) bondedPriority = true;
  }
  if (bondCount_ == 0 || (scanning_ && !g_bondedArmed)) {  // nothing to find, or the app's own scan
    portEXIT_CRITICAL(&g_mux);
    return false;
  }
  clearReconnectPlansLocked();
  g_bondedArmed = true;
  g_pickPolicy = bondedPriority ? PickPolicy::Priority : PickPolicy::First;
  if (bondedPriority) memcpy(g_priorityAddr, priorityAddr, sizeof(g_priorityAddr) - 1);
  openBondedWindowLocked();
  g_lastReconnectMs = g_bondedStartedMs - kReconnectBackoffMs;  // the first pick connects at once
  portEXIT_CRITICAL(&g_mux);
  return true;
}

bool BleKeyboardHost::connectInternal(const char* addr, const bool explicitRequest) {
  if (!begun_ || !addr) return false;
  // The app's own request ends an automatic attempt still dialling, as a pairing scan does.
  if (explicitRequest && g_connecting && !stopConnectInFlight()) return false;
  if (!begun_ || !g_connTask || g_connecting) return false;  // end() may have run during the wait
  if (explicitRequest) {
    portENTER_CRITICAL(&g_mux);
    clearReconnectPlansLocked();
    g_autoReconnect = true;
    portEXIT_CRITICAL(&g_mux);
  }

  uint8_t type = 0;
  bool knownType = false;
  for (uint8_t i = 0; i < deviceCount_; ++i) {
    if (strncmp(devices_[i].addr, addr, sizeof(devices_[i].addr)) == 0) {
      type = devices_[i].addrType;
      knownType = true;
      break;
    }
  }
  for (uint8_t i = 0; i < bondCount_; ++i) {
    if (strncmp(bonds_[i].addr, addr, sizeof(bonds_[i].addr)) == 0) {
      type = bonds_[i].addrType;
      knownType = true;
      break;
    }
  }

  if (!explicitRequest) {
    // poll() copied the pick outside the lock: a drop, a failure or forget() may have cleared it since.
    portENTER_CRITICAL(&g_mux);
    const bool bonded = g_bondedArmed;
    const bool stillPicked =
        bonded && g_candidateReady && !connected_ && strncmp(g_candidateAddr, addr, sizeof(g_candidateAddr)) == 0;
    if (stillPicked) {
      type = g_candidateType;
      knownType = true;
    }
    portEXIT_CRITICAL(&g_mux);
    if (bonded && !stillPicked) return false;
  }

  strncpy(g_targetAddr, addr, sizeof(g_targetAddr) - 1);
  g_targetAddr[sizeof(g_targetAddr) - 1] = '\0';
  g_targetType = type;
  g_targetTryAltType = !knownType;
  g_connecting = true;
  connecting_ = true;
  connectFailed_ = false;
  pairingPasskeyReady_ = false;
  connectFailure_[0] = '\0';
  if (g_connTask) xTaskNotifyGive(g_connTask);
  return true;
}

void BleKeyboardHost::disconnect() {
  g_autoReconnect = false;
  portENTER_CRITICAL(&g_mux);
  const bool bondedScan = g_bondedArmed;
  clearReconnectPlansLocked();
  portEXIT_CRITICAL(&g_mux);
  if (bondedScan) stopScan();
  if (g_connecting) cancelPendingConnect();
  else if (g_client && g_client->isConnected()) g_client->disconnect();
}

// --- Pairings ----------------------------------------------------------------
const PairedHidDevice& BleKeyboardHost::paired(uint8_t i) const {
  static const PairedHidDevice kEmpty{};
  return i < bondCount_ ? bonds_[i] : kEmpty;
}

void BleKeyboardHost::forget(const char* addr) {
  if (!addr) return;
  for (uint8_t i = 0; i < bondCount_; ++i) {
    if (strncmp(bonds_[i].addr, addr, sizeof(bonds_[i].addr)) != 0) continue;
    NimBLEDevice::deleteBond(NimBLEAddress(std::string(bonds_[i].addr), bonds_[i].addrType));
    // Under the lock, for the bonded scan's reads on the NimBLE task. onLinkUp() adds
    // bonds outside it; the scan skips the table while a connect is in progress.
    portENTER_CRITICAL(&g_mux);
    if (strncmp(g_selectedAddr, addr, sizeof(g_selectedAddr)) == 0) clearReconnectPlansLocked();
    if (strncmp(g_candidateAddr, addr, sizeof(g_candidateAddr)) == 0) clearCandidateLocked();
    if (strncmp(g_priorityAddr, addr, sizeof(g_priorityAddr)) == 0) {
      g_priorityAddr[0] = '\0';
      g_pickPolicy = PickPolicy::First;
    }
    for (uint8_t j = i + 1; j < bondCount_; ++j) bonds_[j - 1] = bonds_[j];
    bondCount_--;
    portEXIT_CRITICAL(&g_mux);
    persistBonds();
    return;
  }
}

// --- Translated input --------------------------------------------------------
bool BleKeyboardHost::popKey(KeyEvent& out) {
  portENTER_CRITICAL(&g_mux);
  const bool got = reports.pop(out, millis());
  portEXIT_CRITICAL(&g_mux);
  return got;
}

bool BleKeyboardHost::takeOverflow() {
  portENTER_CRITICAL(&g_mux);
  const bool lost = reports.takeOverflow();
  portEXIT_CRITICAL(&g_mux);
  return lost;
}

void BleKeyboardHost::onReportIngest(const uint8_t* data, size_t len) {
  portENTER_CRITICAL(&g_mux);
  if (connected_) reports.feed(data, len, millis());
  portEXIT_CRITICAL(&g_mux);
}

void BleKeyboardHost::onScanResultIngest(const char* addr, const char* name, int rssi, uint8_t type, bool hid,
                                         bool connectable) {
  if (!addr) return;
  portENTER_CRITICAL(&g_mux);
  if (g_bondedArmed) {
    // Only a bond that can take a connection counts; nothing enters the device list.
    for (uint8_t i = 0; connectable && !connected_ && !g_connecting && i < bondCount_; ++i) {
      if (strncmp(bonds_[i].addr, addr, sizeof(bonds_[i].addr)) != 0) continue;
      const bool failedOne = g_failedAddr[0] && strncmp(g_failedAddr, addr, sizeof(g_failedAddr)) == 0;
      if (g_failedAddr[0] && !failedOne) g_otherBondHeard = true;
      if (failedOne && g_failedCount >= kBondedFailLimit && g_otherBondHeard) break;
      const bool priority =
          g_pickPolicy == PickPolicy::Priority && strncmp(g_priorityAddr, addr, sizeof(g_priorityAddr)) == 0;
      if (!g_candidateAddr[0] || (priority && !g_candidateReady)) {
        memcpy(g_candidateAddr, bonds_[i].addr, sizeof(g_candidateAddr));
        g_candidateType = type;
        g_candidateFirstMs = millis();
        g_candidateReady = g_pickPolicy == PickPolicy::First || priority;
      }
      break;
    }
    portEXIT_CRITICAL(&g_mux);
    return;
  }
  portEXIT_CRITICAL(&g_mux);
  if (!name) return;  // a bonded-scan report that arrived after the pick was cancelled
  // A "real" name (not the address fallback) should never be downgraded back to
  // the address on a later primary-only advertisement.
  const bool realName = name && name[0] && strcmp(name, addr) != 0;
#if !FREEINK_BLE_HID_SHOW_UNNAMED_DEVICES
  if (!realName && !hid) {
#if FREEINK_BLE_HID_SCAN_DEBUG
    Serial.printf("[BleHid] scan filtered: %s name='%s' rssi=%d hid=%d conn=%d type=%u\n", addr, name ? name : "",
                  rssi, hid ? 1 : 0, connectable ? 1 : 0, type);
#endif
    return;
  }
#endif
  portENTER_CRITICAL(&g_mux);

  // Upsert by address.
  uint8_t idx = deviceCount_;
  for (uint8_t i = 0; i < deviceCount_; ++i) {
    if (strncmp(devices_[i].addr, addr, sizeof(devices_[i].addr)) == 0) {
      idx = i;
      break;
    }
  }

  if (idx != deviceCount_) {
    // Known device: refresh RSSI; upgrade to a real name / HID flag if we just
    // learned one (these can arrive in a later advertisement or scan response).
    DiscoveredDevice& d = devices_[idx];
    d.rssi = rssi;
    if (hid) d.hid = true;
    if (connectable) d.connectable = true;
    if (realName) {
      strncpy(d.name, name, sizeof(d.name) - 1);
      d.name[sizeof(d.name) - 1] = '\0';
      d.hasName = true;
    }
    portEXIT_CRITICAL(&g_mux);
    return;
  }

  // New device.
  if (deviceCount_ < kMaxDiscovered) {
    idx = deviceCount_++;
  } else {
    // Full: evict the weakest-RSSI entry if this one is stronger, so nearby
    // input peripherals are not crowded out by distant beacons.
    uint8_t weakest = 0;
    for (uint8_t i = 1; i < deviceCount_; ++i) {
      if (devices_[i].rssi < devices_[weakest].rssi) weakest = i;
    }
    if (rssi <= devices_[weakest].rssi) {
      portEXIT_CRITICAL(&g_mux);
      return;
    }
    idx = weakest;
  }

  DiscoveredDevice& d = devices_[idx];
  strncpy(d.addr, addr, sizeof(d.addr) - 1);
  d.addr[sizeof(d.addr) - 1] = '\0';
  strncpy(d.name, name && name[0] ? name : addr, sizeof(d.name) - 1);
  d.name[sizeof(d.name) - 1] = '\0';
  d.rssi = rssi;
  d.addrType = type;
  d.hasName = realName;
  d.hid = hid;
  d.connectable = connectable;
#if FREEINK_BLE_HID_SCAN_DEBUG
  Serial.printf("[BleHid] scan accepted: idx=%u count=%u addr=%s name='%s' rssi=%d hid=%d conn=%d type=%u\n", idx,
                deviceCount_, d.addr, d.name, d.rssi, d.hid ? 1 : 0, d.connectable ? 1 : 0, d.addrType);
#endif
  portEXIT_CRITICAL(&g_mux);
}

void BleKeyboardHost::onLinkUp(const char* addr, const char* name, uint8_t type) {
  // Resolve a friendly name from the scan or bond lists if the caller has none.
  const char* resolved = (name && name[0] && (!addr || strcmp(name, addr) != 0)) ? name : nullptr;
  if (!resolved && addr) {
    for (uint8_t i = 0; i < deviceCount_; ++i) {
      if (strncmp(devices_[i].addr, addr, sizeof(devices_[i].addr)) == 0 && devices_[i].hasName &&
          devices_[i].name[0] && strcmp(devices_[i].name, addr) != 0) {
        resolved = devices_[i].name;
        break;
      }
    }
  }
  if (!resolved && addr) {
    for (uint8_t i = 0; i < bondCount_; ++i) {
      if (strncmp(bonds_[i].addr, addr, sizeof(bonds_[i].addr)) == 0 && bonds_[i].name[0]) {
        resolved = bonds_[i].name;
        break;
      }
    }
  }
  connAddr_[0] = '\0';
  if (addr) {
    strncpy(connAddr_, addr, sizeof(connAddr_) - 1);
    connAddr_[sizeof(connAddr_) - 1] = '\0';
  }
  connName_[0] = '\0';
  if (resolved) {
    strncpy(connName_, resolved, sizeof(connName_) - 1);
    connName_[sizeof(connName_) - 1] = '\0';
  } else if (addr) {
    strncpy(connName_, addr, sizeof(connName_) - 1);
    connName_[sizeof(connName_) - 1] = '\0';
  }

  // Persist the pairing if new.
  if (addr) {
    bool known = false;
    for (uint8_t i = 0; i < bondCount_; ++i) {
      if (strncmp(bonds_[i].addr, addr, sizeof(bonds_[i].addr)) == 0) {
        if (resolved && strcmp(bonds_[i].name, resolved) != 0) {
          strncpy(bonds_[i].name, resolved, sizeof(bonds_[i].name) - 1);
          bonds_[i].name[sizeof(bonds_[i].name) - 1] = '\0';
          bonds_[i].addrType = type;
          persistBonds();
        }
        known = true;
        break;
      }
    }
    if (!known && bondCount_ < kMaxBonds) {
      PairedHidDevice& b = bonds_[bondCount_++];
      strncpy(b.addr, addr, sizeof(b.addr) - 1);
      b.addr[sizeof(b.addr) - 1] = '\0';
      b.name[0] = '\0';
      if (resolved) {
        strncpy(b.name, resolved, sizeof(b.name) - 1);
        b.name[sizeof(b.name) - 1] = '\0';
      }
      b.addrType = type;
      persistBonds();
    }
  }

  g_reconnectIdx = 0;
  connecting_ = false;
  connected_ = true;
}

void BleKeyboardHost::onLinkDown() {
  portENTER_CRITICAL(&g_mux);
  // The selected peer's link dropped on its own (disconnect() clears the plan
  // first): a fresh bounded plan brings it back.
  if (connected_ && g_selectedAddr[0] && strncmp(g_selectedAddr, connAddr_, sizeof(g_selectedAddr)) == 0) {
    g_selectedAttemptsLeft = kSelectedReconnectAttempts;
    g_selectedStartedMs = millis();
    g_lastReconnectMs = g_selectedStartedMs;
  }
  if (g_bondedArmed) {
    clearCandidateLocked();
    if (connected_) openBondedWindowLocked();  // a drop opens a fresh scan window
  }
  connected_ = false;
  connecting_ = false;
  connAddr_[0] = '\0';
  reports.release();
  portEXIT_CRITICAL(&g_mux);
}

void BleKeyboardHost::onConnectFailed(const char* reason) {
  connected_ = false;
  connecting_ = false;
  portENTER_CRITICAL(&g_mux);
  strncpy(connectFailure_, reason && reason[0] ? reason : "Connection failed", sizeof(connectFailure_) - 1);
  connectFailure_[sizeof(connectFailure_) - 1] = '\0';
  connectFailed_ = true;
  reports.release();
  if (g_selectedAddr[0] || g_bondedArmed) g_lastReconnectMs = millis();  // the next attempt waits from the failure
  if (g_bondedArmed && g_failedAfterLink) {
    if (strncmp(g_failedAddr, g_targetAddr, sizeof(g_failedAddr)) == 0) {
      ++g_failedCount;
    } else {
      memcpy(g_failedAddr, g_targetAddr, sizeof(g_failedAddr));
      g_failedCount = 1;
    }
  }
  if (g_bondedArmed) clearCandidateLocked();
  portEXIT_CRITICAL(&g_mux);
}

bool BleKeyboardHost::takeConnectFailure(char* out, size_t outLen) {
  if (!out || outLen == 0) return false;
  bool failed = false;
  portENTER_CRITICAL(&g_mux);
  if (connectFailed_) {
    strncpy(out, connectFailure_, outLen - 1);
    out[outLen - 1] = '\0';
    connectFailed_ = false;
    failed = true;
  }
  portEXIT_CRITICAL(&g_mux);
  return failed;
}

void BleKeyboardHost::onPairingPasskey(uint32_t passkey) {
  portENTER_CRITICAL(&g_mux);
  pairingPasskey_ = passkey;
  pairingPasskeyReady_ = true;
  portEXIT_CRITICAL(&g_mux);
}

bool BleKeyboardHost::takePairingPasskey(uint32_t& out) {
  bool ready = false;
  portENTER_CRITICAL(&g_mux);
  if (pairingPasskeyReady_) {
    out = pairingPasskey_;
    pairingPasskeyReady_ = false;
    ready = true;
  }
  portEXIT_CRITICAL(&g_mux);
  return ready;
}

// --- NVS persistence ---------------------------------------------------------
bool BleKeyboardHost::firstSavedBond(PairedHidDevice& out) {
  if (!begun_) loadBonds();  // the table in flash; begin() loads it again
  if (bondCount_ == 0 || bonds_[0].addr[0] == '\0') return false;
  out = bonds_[0];
  return true;
}

void BleKeyboardHost::loadBonds() {
  Preferences p;
  if (!p.begin("writer-hid", true)) return;
  bondCount_ = p.getUChar("n", 0);
  if (bondCount_ > kMaxBonds) bondCount_ = kMaxBonds;
  if (bondCount_ > 0) p.getBytes("b", bonds_, bondCount_ * sizeof(PairedHidDevice));
  p.end();
  bool cleaned = false;
  for (uint8_t i = 0; i < bondCount_; ++i) {
    if (bonds_[i].name[0] && strcmp(bonds_[i].name, bonds_[i].addr) == 0) {
      bonds_[i].name[0] = '\0';
      cleaned = true;
    }
  }
  if (cleaned) persistBonds();
}

void BleKeyboardHost::persistBonds() {
  Preferences p;
  if (!p.begin("writer-hid", false)) return;
  p.putUChar("n", bondCount_);
  if (bondCount_ > 0) p.putBytes("b", bonds_, bondCount_ * sizeof(PairedHidDevice));
  p.end();
}

}  // namespace freeink
