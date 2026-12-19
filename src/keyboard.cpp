#include "keyboard.h"
#include "lang.h"
#include <NimBLEDevice.h>

namespace keyboard {

static const NimBLEUUID HID_SERVICE("1812");
static const NimBLEUUID HID_REPORT("2A4D");
static const NimBLEUUID HID_BOOT_KEYBOARD_INPUT("2A22");
static const NimBLEUUID HID_PROTOCOL_MODE("2A4E");
static const NimBLEUUID HID_REPORT_MAP("2A4B");
constexpr uint16_t APPEARANCE_KEYBOARD = 0x03C1;

constexpr uint32_t REPEAT_DELAY_MS = 500;
constexpr uint32_t REPEAT_INTERVAL_MS = 60;

static State currentState = State::Scanning;
static NimBLEClient *client = nullptr;
static NimBLEAddress candidateAddress;
static char candidateName[32];
static volatile bool foundCandidate = false;
static volatile bool disconnected = false;
static uint32_t pairingPasskey = 0;
static char name[32] = "";
// The candidate being connected has no bond yet, so it will ask for the passkey.
static bool newPairing = false;

// Raw 8-byte input reports, handed from the BLE task to loop()
static QueueHandle_t reportQueue;
static uint8_t lastReport[8];
static bool capsLock = false;
static uint8_t repeatUsage = 0;
static uint32_t repeatNext = 0;

// ---- German QWERTZ mapping -------------------------------------------------

struct KeyMap { uint8_t usage; uint16_t normal, shift, altgr; };

static const KeyMap KEYMAP[] = {
  {0x1E, '1', '!', 0},    {0x1F, '2', '"', 0xB2}, {0x20, '3', 0xA7, 0xB3}, {0x21, '4', '$', 0},
  {0x22, '5', '%', 0},    {0x23, '6', '&', 0},    {0x24, '7', '/', '{'},   {0x25, '8', '(', '['},
  {0x26, '9', ')', ']'},  {0x27, '0', '=', '}'},  {0x2D, 0xDF, '?', '\\'}, {0x2E, 0xB4, '`', 0},
  {0x2F, 0xFC, 0xDC, 0},  {0x30, '+', '*', '~'},  {0x31, '#', '\'', 0},    {0x32, '#', '\'', 0},
  {0x33, 0xF6, 0xD6, 0},  {0x34, 0xE4, 0xC4, 0},  {0x35, '^', 0xB0, 0},    {0x36, ',', ';', 0},
  {0x37, '.', ':', 0},    {0x38, '-', '_', 0},    {0x64, '<', '>', '|'},   {0x2C, ' ', ' ', ' '},
};

// Option-key combinations on Mac-layout keyboards (left Alt)
static const KeyMap MAC_OPTION[] = {
  {0x0F, '@', 0, 0},  {0x22, '[', 0, 0},  {0x23, ']', 0, 0},      {0x25, '{', 0, 0},
  {0x26, '}', 0, 0},  {0x24, '|', '\\', 0}, {0x11, '~', 0, 0},  {0x08, 0x20AC, 0, 0},
};

// ---- US QWERTY mapping (lang::Layout::Us) ------------------------------------
// AltGr (right Alt) as on "US International": umlauts and accents without dead keys.

static const KeyMap US_KEYMAP[] = {
  {0x1E, '1', '!', 0xA1},  {0x1F, '2', '@', 0xB2},   {0x20, '3', '#', 0xB3},   {0x21, '4', '$', 0xA4},
  {0x22, '5', '%', 0x20AC}, {0x23, '6', '^', 0xBC},  {0x24, '7', '&', 0xBD},   {0x25, '8', '*', 0xBE},
  {0x26, '9', '(', 0x2018}, {0x27, '0', ')', 0x2019}, {0x2D, '-', '_', 0xA5},  {0x2E, '=', '+', 0xD7},
  {0x2F, '[', '{', 0xAB},  {0x30, ']', '}', 0xBB},   {0x31, '\\', '|', 0xAC},  {0x32, '\\', '|', 0xAC},
  {0x33, ';', ':', 0xB6},  {0x34, '\'', '"', 0xB4},  {0x35, '`', '~', 0},     {0x36, ',', '<', 0xE7},
  {0x37, '.', '>', 0},     {0x38, '/', '?', 0xBF},   {0x64, '\\', '|', 0},     {0x2C, ' ', ' ', ' '},
};

// AltGr + letter: lower and upper case.
struct AltLetter { char key; uint16_t lower, upper; };
static const AltLetter US_ALTGR_LETTERS[] = {
  {'q', 0xE4, 0xC4}, {'w', 0xE5, 0xC5}, {'e', 0xE9, 0xC9}, {'t', 0xFE, 0xDE}, {'y', 0xFC, 0xDC},
  {'u', 0xFA, 0xDA}, {'i', 0xED, 0xCD}, {'o', 0xF3, 0xD3}, {'p', 0xF6, 0xD6}, {'a', 0xE1, 0xC1},
  {'s', 0xDF, 0xA7}, {'d', 0xF0, 0xD0}, {'l', 0xF8, 0xD8}, {'z', 0xE6, 0xC6}, {'c', 0xA9, 0xA2},
  {'n', 0xF1, 0xD1}, {'m', 0xB5, 0xB5},
};

static uint16_t mapKeyUs(uint8_t usage, uint8_t mods) {
  bool shift = mods & (MOD_LSHIFT | MOD_RSHIFT);
  bool altgr = mods & MOD_RALT;
  bool option = mods & MOD_LALT;
  if (mods & (MOD_LCTRL | MOD_RCTRL | MOD_LGUI | MOD_RGUI)) return 0;  // shortcuts
  if (option) {  // Mac: the two a German writer misses most
    if (usage == 0x16) return 0xDF;              // Option+S: ß
    if (usage == 0x1F && shift) return 0x20AC;   // Option+Shift+2: €
    return 0;
  }
  if (usage >= 0x04 && usage <= 0x1D) {
    char c = 'a' + (usage - 0x04);
    bool upper = shift != capsLock;
    if (altgr) {
      for (const auto &a : US_ALTGR_LETTERS)
        if (a.key == c) return upper ? a.upper : a.lower;
      return 0;
    }
    return upper ? c - 32 : c;
  }
  for (const auto &k : US_KEYMAP) {
    if (k.usage != usage) continue;
    if (altgr) return k.altgr;
    return shift ? k.shift : k.normal;
  }
  return 0;
}

static uint16_t mapKey(uint8_t usage, uint8_t mods) {
  if (lang::layout() == lang::Layout::Us) return mapKeyUs(usage, mods);
  bool shift = mods & (MOD_LSHIFT | MOD_RSHIFT);
  bool altgr = mods & MOD_RALT;
  bool option = mods & MOD_LALT;
  if (mods & (MOD_LCTRL | MOD_RCTRL | MOD_LGUI | MOD_RGUI)) return 0;  // shortcuts

  if (option) {
    for (const auto &k : MAC_OPTION)
      if (k.usage == usage) return shift && k.shift ? k.shift : k.normal;
    return 0;
  }
  if (usage >= 0x04 && usage <= 0x1D) {  // letters, with Y and Z swapped
    char c = 'a' + (usage - 0x04);
    if (c == 'y') c = 'z'; else if (c == 'z') c = 'y';
    if (altgr) {
      if (c == 'q') return '@';
      if (c == 'e') return 0x20AC;
      if (c == 'm') return 0xB5;
      return 0;
    }
    bool upper = shift != capsLock;
    return upper ? c - 32 : c;
  }
  for (const auto &k : KEYMAP) {
    if (k.usage != usage) continue;
    if (altgr) return k.altgr;
    return shift ? k.shift : k.normal;
  }
  return 0;
}

// ---- BLE callbacks (run on the NimBLE task) -------------------------------

static NimBLEAddress refusedAddress;
static uint32_t refusedAt = 0;
constexpr uint32_t REFUSED_SKIP_MS = 2 * 60 * 1000;

class ScanCallbacks : public NimBLEScanCallbacks {
  void onResult(const NimBLEAdvertisedDevice *dev) override {
    if (foundCandidate) return;
    // A bonded keyboard reconnecting often advertises without the HID service or appearance.
    bool isKeyboard = dev->isAdvertisingService(HID_SERVICE) || dev->getAppearance() == APPEARANCE_KEYBOARD ||
                      NimBLEDevice::isBonded(dev->getAddress());
    if (!isKeyboard || !dev->isConnectable()) return;
    // A keyboard that refused us (bonded to another host, not in pairing mode) is skipped for
    // a while, or it keeps winning the scan and a keyboard really in pairing mode goes unseen.
    if (dev->getAddress() == refusedAddress && millis() - refusedAt < REFUSED_SKIP_MS &&
        !NimBLEDevice::isBonded(dev->getAddress()))
      return;
    Serial.printf("ble: found keyboard %s (%s, %d dBm%s)\n", dev->getName().c_str(),
                  dev->getAddress().toString().c_str(), dev->getRSSI(),
                  NimBLEDevice::isBonded(dev->getAddress()) ? ", bonded" : "");
    candidateAddress = dev->getAddress();
    strlcpy(candidateName, dev->haveName() ? dev->getName().c_str() : "", sizeof(candidateName));
    foundCandidate = true;
    NimBLEDevice::getScan()->stop();
  }
};

class ClientCallbacks : public NimBLEClientCallbacks {
  void onDisconnect(NimBLEClient *, int reason) override {
    Serial.printf("ble: disconnected (reason %d)\n", reason);
    disconnected = true;
  }
  uint32_t onPassKeyDisplay(NimBLEConnInfo &) override {
    Serial.printf("ble: passkey requested, showing %06lu\n", (unsigned long)pairingPasskey);
    return pairingPasskey;
  }
  void onConfirmPasskey(NimBLEConnInfo &info, uint32_t) override {
    NimBLEDevice::injectConfirmPasskey(info, true);
  }
  void onAuthenticationComplete(NimBLEConnInfo &info) override {
    Serial.printf("ble: auth complete, encrypted=%d bonded=%d\n", info.isEncrypted(), info.isBonded());
  }
};

static ScanCallbacks scanCallbacks;
static ClientCallbacks clientCallbacks;

// N-key-rollover keyboards (e.g. Cherry MX-LP 2.1) send a bitmap with one bit per key
// instead of six key codes. Where the modifiers and the bitmap sit, and which usage the
// first bit stands for, comes from the keyboard's HID report map, never from a guess.
struct NkroLayout {
  bool valid;
  size_t len;        // report length in bytes, without the report ID
  int modsBit;       // bit offset of the 8 modifier bits, -1 if none
  int bitmapBit;     // bit offset of the key bitmap
  uint8_t usageMin;  // usage of the bitmap's first bit
  int count;         // number of bits in the bitmap
};
static NkroLayout nkro = {};

static void parseReportMap(const uint8_t *d, size_t n) {
  nkro = {};
  uint16_t usagePage = 0;
  uint32_t reportSize = 0, reportCount = 0, usageMin = 0;
  bool haveUsageMin = false;
  int bits = 0, modsBit = -1, bitmapBit = -1, bitmapCount = 0;
  uint8_t bitmapMin = 0;
  auto finishReport = [&]() {
    if (!nkro.valid && bitmapBit >= 0 && bits % 8 == 0) {
      nkro = {true, (size_t)(bits / 8), modsBit, bitmapBit, bitmapMin, bitmapCount};
    }
    bits = 0;
    modsBit = bitmapBit = -1;
  };
  for (size_t i = 0; i < n;) {
    uint8_t prefix = d[i];
    if (prefix == 0xFE) {  // long item: skip
      if (i + 1 >= n) break;
      i += 3 + d[i + 1];
      continue;
    }
    uint8_t size = prefix & 3;
    if (size == 3) size = 4;
    if (i + 1 + size > n) break;
    uint32_t value = 0;
    for (uint8_t b = 0; b < size; b++) value |= (uint32_t)d[i + 1 + b] << (8 * b);
    uint8_t type = (prefix >> 2) & 3, tag = prefix >> 4;
    if (type == 1) {  // global
      if (tag == 0) usagePage = value;
      else if (tag == 7) reportSize = value;
      else if (tag == 9) reportCount = value;
      else if (tag == 8) finishReport();  // report ID: a new report starts
    } else if (type == 2) {  // local
      if (tag == 1) { usageMin = value; haveUsageMin = true; }
    } else if (type == 0) {  // main
      if (tag == 8) {  // input
        bool constant = value & 1, variable = value & 2;
        if (!constant && variable && usagePage == 7 && reportSize == 1 && haveUsageMin) {
          if (usageMin == 0xE0 && reportCount == 8) {
            modsBit = bits;
          } else if (reportCount > 8 && bitmapBit < 0) {
            bitmapBit = bits;
            bitmapMin = usageMin;
            bitmapCount = reportCount;
          }
        }
        bits += reportSize * reportCount;
      }
      if (tag == 8 || tag == 9 || tag == 11) haveUsageMin = false;  // locals end with a main item
    }
    i += 1 + size;
  }
  finishReport();
  if (nkro.valid)
    Serial.printf("ble: nkro report len=%u mods@%d bitmap@%d usage %u..%u\n", (unsigned)nkro.len,
                  nkro.modsBit, nkro.bitmapBit, nkro.usageMin, nkro.usageMin + nkro.count - 1);
}

static bool bitAt(const uint8_t *data, int bit) { return data[bit / 8] & (1 << (bit % 8)); }

static void onReport(NimBLERemoteCharacteristic *, uint8_t *data, size_t len, bool) {
  // Standard keyboard input report: modifiers, reserved, 6 key codes. Some keyboards
  // (e.g. Logitech K650) leave out the reserved byte. NKRO bitmaps are converted into the
  // same 8-byte form (first six pressed keys). Other reports (media keys, mouse) are ignored.
  uint8_t report[8] = {0};
  if (len == 8) {
    memcpy(report, data, 8);
  } else if (len == 7) {
    report[0] = data[0];
    memcpy(report + 2, data + 1, 6);
  } else if (nkro.valid && len == nkro.len) {
    if (nkro.modsBit >= 0)
      for (int b = 0; b < 8; b++)
        if (bitAt(data, nkro.modsBit + b)) report[0] |= 1 << b;
    int slot = 2;
    for (int k = 0; k < nkro.count && slot < 8; k++) {
      int usage = nkro.usageMin + k;
      if (usage > 0x03 && usage < 0xE0 && bitAt(data, nkro.bitmapBit + k)) report[slot++] = usage;
    }
  } else {
    static int ignored = 0;
    if (ignored < 3) {
      ignored++;
      Serial.printf("ble: ignored report len=%u\n", (unsigned)len);
    }
    return;
  }
  xQueueSend(reportQueue, report, 0);
}

// ---- Connection handling (runs in loop) ------------------------------------

// Scanning keeps the radio on. Right after a disconnect a keyboard is usually about to
// come back, so the first minute listens almost all the time; after that a quarter of
// the time is enough to notice a keyboard that is switched on or put into pairing mode.
constexpr uint32_t FULL_SCAN_MS = 60 * 1000;
static uint32_t scanStartedAt = 0;
static bool scanThrottled = false;

static void startScan(uint16_t window = 99) {
  currentState = State::Scanning;
  foundCandidate = false;
  NimBLEScan *scan = NimBLEDevice::getScan();
  scan->stop();
  scan->setScanCallbacks(&scanCallbacks, false);
  scan->setActiveScan(true);
  scan->setInterval(100);
  scan->setWindow(window);
  scan->start(0, false, true);
  scanStartedAt = millis();
  scanThrottled = window < 99;
  Serial.printf("ble: scanning for keyboards (%u %%)\n", window);
}

static bool subscribeReports() {
  NimBLERemoteService *svc = client->getService(HID_SERVICE);
  if (!svc) return false;
  nkro = {};
  NimBLERemoteCharacteristic *mapChr = svc->getCharacteristic(HID_REPORT_MAP);
  if (mapChr && mapChr->canRead()) {
    NimBLEAttValue map = mapChr->readValue();
    parseReportMap(map.data(), map.size());
  }
  int subscribed = 0;
  for (auto *chr : svc->getCharacteristics(true))
    if (chr->getUUID() == HID_REPORT && chr->canNotify() && chr->subscribe(true, onReport)) subscribed++;
  if (subscribed == 0) {
    // Fall back to the boot protocol, which every keyboard must support.
    auto *mode = svc->getCharacteristic(HID_PROTOCOL_MODE);
    auto *boot = svc->getCharacteristic(HID_BOOT_KEYBOARD_INPUT);
    if (mode && boot) {
      mode->writeValue(static_cast<uint8_t>(0), false);
      if (boot->subscribe(true, onReport)) subscribed++;
    }
  }
  Serial.printf("ble: subscribed to %d report(s)\n", subscribed);
  return subscribed > 0;
}

// A bonded keyboard often reconnects without advertising its name; every BLE device
// also exposes it as the GAP Device Name characteristic once connected.
static void resolveName() {
  if (candidateName[0]) {
    strlcpy(name, candidateName, sizeof(name));
    return;
  }
  strlcpy(name, L("Tastatur", "Keyboard"), sizeof(name));
  NimBLERemoteService *gap = client->getService(NimBLEUUID("1800"));
  NimBLERemoteCharacteristic *chr = gap ? gap->getCharacteristic(NimBLEUUID("2A00")) : nullptr;
  if (chr && chr->canRead()) {
    std::string value = chr->readValue();
    if (!value.empty()) strlcpy(name, value.c_str(), sizeof(name));
  }
}

static void connectCandidate() {
  currentState = State::Connecting;
  strlcpy(name, candidateName[0] ? candidateName : L("Tastatur", "Keyboard"), sizeof(name));
  if (!client) {
    client = NimBLEDevice::createClient();
    client->setClientCallbacks(&clientCallbacks, false);
    client->setConnectTimeout(5000);
  }
  disconnected = false;
  const char *failed = nullptr;
  if (!client->connect(candidateAddress)) failed = "connect";
  else if (!client->secureConnection()) failed = "pairing";
  else if (!subscribeReports()) failed = "subscribe";
  bool ok = !failed;
  if (!ok) {
    Serial.printf("ble: %s failed (error %d), rescanning\n", failed, client->getLastError());
    if (!strcmp(failed, "connect")) {
      refusedAddress = candidateAddress;
      refusedAt = millis();
    }
    if (client->isConnected()) client->disconnect();
    startScan();
    return;
  }
  resolveName();
  memset(lastReport, 0, sizeof(lastReport));
  xQueueReset(reportQueue);
  currentState = State::Connected;
  Serial.printf("ble: connected to %s\n", name);
}

void begin() {
  reportQueue = xQueueCreate(32, 8);
  pairingPasskey = 100000 + esp_random() % 900000;
  NimBLEDevice::init("Hermes 3000");
  NimBLEDevice::setPower(9);
  // Bond, let the keyboard decide on MITM, allow secure connections. We can display a
  // passkey, which is what keyboards (KeyboardOnly) need for passkey entry.
  NimBLEDevice::setSecurityAuth(true, false, true);
  NimBLEDevice::setSecurityIOCap(BLE_HS_IO_DISPLAY_ONLY);
  startScan();
}

void update() {
  if (currentState == State::Scanning && !foundCandidate && !scanThrottled &&
      millis() - scanStartedAt > FULL_SCAN_MS)
    startScan(25);
  if (currentState == State::Connected && (disconnected || !client->isConnected())) {
    repeatUsage = 0;
    memset(lastReport, 0, sizeof(lastReport));
    startScan();
  }
  if (currentState == State::Connecting) {
    connectCandidate();  // blocks while the keyboard waits for the passkey
  } else if (currentState == State::Scanning && foundCandidate) {
    // Connect on the NEXT call, so the status line can show the passkey first: the
    // display does not refresh while secureConnection() waits for it.
    currentState = State::Connecting;
    newPairing = !NimBLEDevice::isBonded(candidateAddress);
    strlcpy(name, candidateName[0] ? candidateName : L("Tastatur", "Keyboard"), sizeof(name));
  }
}

bool pairingNew() { return currentState == State::Connecting && newPairing; }

State state() { return currentState; }
const char *deviceName() { return name; }
uint32_t passkey() { return pairingPasskey; }

static bool contains(const uint8_t *report, uint8_t usage) {
  for (int i = 2; i < 8; i++)
    if (report[i] == usage) return true;
  return false;
}

// Newly pressed keys from the last report, in case one report carries several.
static uint8_t pending[6];
static int pendingCount = 0;

bool nextEvent(KeyEvent &ev) {
  uint8_t report[8];
  while (pendingCount == 0 && xQueueReceive(reportQueue, report, 0) == pdTRUE) {
    for (int i = 2; i < 8; i++)
      if (report[i] > 0x03 && !contains(lastReport, report[i])) pending[pendingCount++] = report[i];
    if (!contains(report, repeatUsage)) repeatUsage = 0;
    memcpy(lastReport, report, sizeof(report));
  }
  if (pendingCount > 0) {
    uint8_t usage = pending[0];
    memmove(pending, pending + 1, --pendingCount);
    uint8_t mods = lastReport[0];
    if (usage == KEY_CAPSLOCK) {
      capsLock = !capsLock;
      return nextEvent(ev);
    }
    // Shortcuts (Ctrl/Cmd + key) do not auto-repeat.
    bool shortcut = mods & (MOD_LCTRL | MOD_RCTRL | MOD_LGUI | MOD_RGUI);
    repeatUsage = shortcut ? 0 : usage;
    repeatNext = millis() + REPEAT_DELAY_MS;
    ev = {usage, mods, mapKey(usage, mods)};
    return true;
  }
  if (repeatUsage && millis() >= repeatNext) {
    repeatNext = millis() + REPEAT_INTERVAL_MS;
    ev = {repeatUsage, lastReport[0], mapKey(repeatUsage, lastReport[0])};
    return true;
  }
  return false;
}

bool keyHeld() {
  for (int i = 2; i < 8; i++)
    if (lastReport[i]) return true;
  return false;
}

void forgetBonds() { NimBLEDevice::deleteAllBonds(); }

bool hasBond() { return NimBLEDevice::getNumBonds() > 0; }

}  // namespace keyboard
