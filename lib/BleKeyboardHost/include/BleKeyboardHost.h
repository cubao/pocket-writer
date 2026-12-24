#pragma once

// FreeInk SDK — BLE HID host (singleton).
//
// Pairs with and connects to a Bluetooth Low Energy HID peripheral (central
// role) and exposes translated key events (printable chars + a SpecialKey enum)
// plus scan/pair/connect controls for a settings UI. One peripheral at a time.
//
// Pocket Writer port. Only the keyboard central is built.
//
// Memory: all storage is fixed-capacity (no std::vector / heap in the hot path).
// BLE callbacks run on the NimBLE host task and hand data to the app through a
// small spinlock-guarded ring; drain it from the main loop with popKey().
//
// BLE-only — the ESP32-C3/S3 has no Bluetooth Classic radio, so Classic-only HID
// peripherals cannot connect.

#include <stddef.h>
#include <stdint.h>

#include <atomic>

namespace freeink {

// Which bonded peer armBondedReconnect() takes when more than one advertises.
enum class PickPolicy : uint8_t { Priority = 0, First = 1 };

// Non-character keys an editor/UI cares about. Printable keys arrive as `ch`.
enum class SpecialKey : uint8_t {
  None = 0,
  Enter,
  Backspace,
  Tab,
  Escape,
  Delete,
  Left,
  Right,
  Up,
  Down,
  Home,
  End,
  PageUp,
  PageDown,
};

// One decoded key press (or auto-repeat). `pressed` is always true today — the
// host emits on the press edge and synthesizes repeats while a key is held; key
// releases are tracked internally for repeat but not surfaced.
struct KeyEvent {
  char ch = 0;                          // printable ASCII, or 0 for a special key
  uint8_t keycode = 0;                  // raw HID usage id
  uint8_t mods = 0;                     // HID modifier bitmask (ctrl/shift/alt/gui)
  SpecialKey special = SpecialKey::None;
  bool pressed = true;
};

// A BLE device seen during a scan.
struct DiscoveredDevice {
  char addr[18] = {0};  // "AA:BB:CC:DD:EE:FF"
  char name[32] = {0};  // falls back to the address when no name was received
  int rssi = 0;
  uint8_t addrType = 0;  // BLE address type, needed to reconnect
  bool hasName = false;  // true when the advertised name was actually received
  bool hid = false;      // advertises the HID service (0x1812)
  bool connectable = false;
};

// A BLE HID peripheral the host has bonded with (persisted in NVS for auto-reconnect).
struct PairedHidDevice {
  char addr[18] = {0};
  char name[32] = {0};
  uint8_t addrType = 0;
};
using PairedKeyboard = PairedHidDevice;  // Backward-compatible SDK name.

class BleKeyboardHost {
 public:
  static constexpr uint8_t kMaxDiscovered = 24;
  static constexpr uint8_t kMaxBonds = 4;
  static BleKeyboardHost& getInstance();

  // Init the NimBLE central, security (display passkey), and load the saved
  // pairing list. Safe to call once. Returns false if BLE init failed.
  bool begin(const char* hostName = "FreeInk");

  // Fully tear down the BLE stack: stop scanning, drop the link, delete the
  // connection task, and NimBLEDevice::deinit() so the NimBLE host + controller
  // RAM (tens of KB) is returned to the heap. Use this — not disconnect() — when
  // the user turns Bluetooth off, so memory-hungry work (e.g. Wi-Fi transfer) can
  // allocate again. Bonds persist in NVS; begin() re-inits cleanly afterwards.
  // Must run at normal CPU frequency (controller deinit), like begin().
  //
  // Returns true once the stack is down. It waits at most timeoutMs (capped at
  // 2 s) for the connection task to leave a connect, pairing or discovery wait
  // and for the link to finish closing. When that takes longer, nothing is
  // deleted under NimBLE: end() returns false, isStopping() stays true and a
  // later end() carries on from there. end(0) never waits. Safe to call from
  // more than one task: while one end() runs, another returns false at once
  // (still stopping) instead of tearing down alongside it.
  bool end(uint32_t timeoutMs = 1000);

  // True from an end() that returned false until one returns true. begin() is
  // refused meanwhile.
  bool isStopping() const;

  // Pump per main-loop iteration: drives auto-reconnect and key auto-repeat.
  // Cheap; never blocks.
  void poll();

  // True while the NimBLE stack is initialized (between a successful begin() and
  // end()). Lets the app gate CPU-frequency and lifecycle decisions on whether BLE
  // is actually resident, independent of the user's on/off preference.
  bool isRunning() const { return begun_; }

  // --- Discovery -------------------------------------------------------------
  void startScan(uint32_t ms = 5000);
  void stopScan();
  bool isScanning() const { return scanning_; }
  uint8_t deviceCount() const { return deviceCount_; }
  const DiscoveredDevice& device(uint8_t i) const;
  // Free scan bookkeeping after connecting, to reclaim RAM while writing.
  void releaseScanResults();

  // --- Connection ------------------------------------------------------------
  // Begin an async connect to a scanned/bonded address. isConnected() flips once
  // the link is encrypted and the HID input report is subscribed. An attempt still in
  // progress (an automatic reconnect or an earlier connect()) is ended first; the
  // call waits for that, at most about 8.5 s (usually milliseconds), and returns
  // false if it could not end it.
  bool connect(const char* addr);
  // Reconnect to one bonded peer only, for a bounded time: at most six attempts,
  // each four seconds after the last one failed, none started later than 120
  // seconds after arming, and no fallback to the other bonds. For an app that
  // knows which remote it wants and should not spend the radio on the others.
  // Refused (false) for an address that is not bonded, before begin(), while
  // scanning, connecting or connected, or while a plan is already armed.
  // connect(), disconnect(), end(), and forget() of that peer cancel the plan; a
  // link to the peer that later drops on its own starts a fresh one.
  bool armSelectedPeerReconnect(const char* addr);
  // Reconnect to whichever bonded peer is switched on: scan (passive) and connect
  // to a bond heard advertising. First takes the first one heard; Priority waits up
  // to three seconds for priorityAddr before taking another (no bonded priorityAddr
  // acts as First). Advertisers stay out of the device list. New 5 s scans start
  // for up to 120 seconds after arming, and again after a link drops. A bond whose
  // link comes up and then fails twice (service, pairing or HID setup) is skipped
  // until then, once another bond has been heard; connect timeouts do not count.
  // While armed, the turn over the
  // bonds and a selected plan do not run. Refused (false) before begin(), with no
  // bonds, or during the app's own scan. connect(), disconnect(), startScan(),
  // armSelectedPeerReconnect() and end() cancel it.
  bool armBondedReconnect(PickPolicy policy, const char* priorityAddr);
  // Drop the link and pause auto-reconnect until the next connect() or begin().
  void disconnect();
  bool isConnected() const { return connected_; }
  bool isConnecting() const { return connecting_; }
  const char* connectedName() const { return connName_; }
  // Address of the peer on the live link ("" when none). Settings kept per remote
  // must use this rather than the address the app asked for: auto-reconnect can
  // bring up another bonded peer.
  const char* connectedAddr() const { return connAddr_; }
  bool takeConnectFailure(char* out, size_t outLen);
  bool takePairingPasskey(uint32_t& out);

  // --- Pairings (persisted) --------------------------------------------------
  // The first saved bond. With the radio off it loads the table from flash (begin()
  // loads it again). False when none.
  bool firstSavedBond(PairedHidDevice& out);
  uint8_t pairedCount() const { return bondCount_; }
  const PairedHidDevice& paired(uint8_t i) const;
  void forget(const char* addr);

  // --- Translated input ------------------------------------------------------
  // Pop the next key event. Returns false when the queue is empty.
  bool popKey(KeyEvent& out);
  bool takeOverflow();

  // --- Internal: called by the NimBLE backend (not for app use). These keep the
  // public header free of NimBLE types — the .cpp translates BLE objects into
  // these plain calls. -------------------------------------------------------
  void onScanResultIngest(const char* addr, const char* name, int rssi, uint8_t type, bool hid, bool connectable);
  void onReportIngest(const uint8_t* data, size_t len);
  void onLinkUp(const char* addr, const char* name, uint8_t type);
  void onLinkDown();
  void onConnectFailed(const char* reason);
  void onPairingPasskey(uint32_t passkey);

 private:
  bool connectInternal(const char* addr, bool explicitRequest);
  void persistBonds();
  void loadBonds();
  BleKeyboardHost() = default;
  BleKeyboardHost(const BleKeyboardHost&) = delete;
  BleKeyboardHost& operator=(const BleKeyboardHost&) = delete;

  // Plain, NimBLE-free state. The NimBLE
  // objects, spinlock, and connection task live file-static in the .cpp so this
  // header pulls in nothing.
  DiscoveredDevice devices_[kMaxDiscovered];
  uint8_t deviceCount_ = 0;
  PairedHidDevice bonds_[kMaxBonds];
  uint8_t bondCount_ = 0;
  char connName_[32] = {0};
  char connAddr_[18] = {0};
  char connectFailure_[48] = {0};
  volatile uint32_t pairingPasskey_ = 0;
  volatile bool connected_ = false;
  volatile bool connecting_ = false;
  volatile bool connectFailed_ = false;
  volatile bool pairingPasskeyReady_ = false;
  volatile bool scanning_ = false;
  // Atomic: read from other tasks (isRunning) while end() clears it after
  // raising the stopping flag.
  std::atomic<bool> begun_{false};
};

}  // namespace freeink

// App-friendly accessors. BleKbd is kept for source compatibility.
#define BleHid ::freeink::BleKeyboardHost::getInstance()
#define BleKbd ::freeink::BleKeyboardHost::getInstance()
