// =============================================================================
//  ble_hid.cpp - BLE-HID wireless keystroke injection (NimBLE keyboard).
//  Advertises as a Bluetooth keyboard; once a host pairs, types an operator-
//  entered line. For AUTHORIZED physical/SE assessments only. Gated by
//  gFlags.allowActive + confirm.
//
//  *** API NOTE ***  Uses NimBLEHIDDevice; the API is NimBLE-version-sensitive.
//  If this file won't compile, build with -DCARDOPS_WITH_BLE_HID=0 (keeps BLE
//  scan/GATT). Marked VERIFY where the HID plumbing may differ by version.
// =============================================================================
#include "../config.h"

#if CARDOPS_WITH_BLE && CARDOPS_WITH_BLE_HID

#include "modules.h"
#include "../ui.h"
#include "../session.h"
#include <NimBLEDevice.h>
#include <NimBLEHIDDevice.h>

namespace mod {

// Standard boot-keyboard report map (8-byte input report).
static const uint8_t REPORT_MAP[] = {
  0x05,0x01, 0x09,0x06, 0xA1,0x01,
  0x05,0x07, 0x19,0xE0, 0x29,0xE7, 0x15,0x00, 0x25,0x01, 0x75,0x01, 0x95,0x08, 0x81,0x02,
  0x95,0x01, 0x75,0x08, 0x81,0x03,
  0x95,0x06, 0x75,0x08, 0x15,0x00, 0x25,0x65, 0x05,0x07, 0x19,0x00, 0x29,0x65, 0x81,0x00,
  0xC0 };

static volatile bool s_connected = false;
class HidCb : public NimBLEServerCallbacks {
  void onConnect(NimBLEServer*) override    { s_connected = true; }
  void onDisconnect(NimBLEServer*) override { s_connected = false; }
};
static HidCb s_cb;

// Map a US-layout printable ASCII char to (modifier, HID usage). Returns false
// for unsupported chars.
static bool asciiToHid(char c, uint8_t& mod, uint8_t& key) {
  mod = 0; key = 0;
  if (c >= 'a' && c <= 'z') { key = 0x04 + (c - 'a'); return true; }
  if (c >= 'A' && c <= 'Z') { mod = 0x02; key = 0x04 + (c - 'A'); return true; }
  if (c >= '1' && c <= '9') { key = 0x1E + (c - '1'); return true; }
  if (c == '0') { key = 0x27; return true; }
  switch (c) {
    case ' ': key = 0x2C; return true;
    case '-': key = 0x2D; return true;
    case '=': key = 0x2E; return true;
    case '.': key = 0x37; return true;
    case ',': key = 0x36; return true;
    case '/': key = 0x38; return true;
    case ';': key = 0x33; return true;
    case '\'':key = 0x34; return true;
    case '\\':key = 0x31; return true;
    case '_': mod = 0x02; key = 0x2D; return true;
    case ':': mod = 0x02; key = 0x33; return true;
    case '!': mod = 0x02; key = 0x1E; return true;
    case '@': mod = 0x02; key = 0x1F; return true;
    case '#': mod = 0x02; key = 0x20; return true;
    case '$': mod = 0x02; key = 0x21; return true;
    case '%': mod = 0x02; key = 0x22; return true;
    case '&': mod = 0x02; key = 0x24; return true;
    case '*': mod = 0x02; key = 0x25; return true;
    case '(': mod = 0x02; key = 0x26; return true;
    case ')': mod = 0x02; key = 0x27; return true;
  }
  return false;
}

static void sendKey(NimBLECharacteristic* input, uint8_t mod, uint8_t key) {
  uint8_t rpt[8] = { mod, 0, key, 0, 0, 0, 0, 0 };
  input->setValue(rpt, 8); input->notify();
  delay(8);
  uint8_t rel[8] = { 0 };
  input->setValue(rel, 8); input->notify();
  delay(8);
}

void bleHid() {
  if (!gFlags.allowActive) { ui::confirm("Blocked","Enable Active TX","in Settings (RoE)."); return; }
  String text = ui::textInput("Type on target", "");
  if (text.isEmpty()) return;
  if (!ui::confirm("BLE keyboard?", "pairs then types", "authorized target only")) return;

  NimBLEDevice::init("Keyboard");
  NimBLEServer* server = NimBLEDevice::createServer();
  server->setCallbacks(&s_cb);
  NimBLEHIDDevice* hid = new NimBLEHIDDevice(server);
  NimBLECharacteristic* input = hid->inputReport(1);   // report id 1
  hid->manufacturer()->setValue("CardOps");
  hid->pnp(0x02, 0xe502, 0xa111, 0x0210);
  hid->hidInfo(0x00, 0x01);
  hid->reportMap((uint8_t*)REPORT_MAP, sizeof(REPORT_MAP));
  hid->startServices();

  NimBLEAdvertising* adv = NimBLEDevice::getAdvertising();
  adv->setAppearance(0x03C1);                          // HID keyboard
  adv->addServiceUUID(hid->hidService()->getUUID());
  adv->start();

  ui::LogPane pane("BLE-HID");
  pane.push("advertising as keyboard");
  pane.push("pair from the target...");
  uint32_t t0 = millis();
  while (!s_connected && millis() - t0 < 60000) {
    if (pane.pumpExit()) { NimBLEDevice::deinit(true); return; }
    delay(100);
  }
  if (!s_connected) { pane.push("no pairing"); NimBLEDevice::deinit(true);
                      while (!pane.pumpExit()) delay(20); return; }

  pane.push("paired - typing");
  delay(800);
  for (size_t i = 0; i < text.length(); ++i) {
    uint8_t mod, key;
    if (asciiToHid(text[i], mod, key)) sendKey(input, mod, key);
  }
  sendKey(input, 0, 0x28);   // ENTER
  session::bump("ble_hid_runs");
  pane.push("done");
  while (!pane.pumpExit()) delay(20);
  NimBLEDevice::deinit(true);
}

}  // namespace mod

#else  // BLE-HID disabled
#include "modules.h"
#include "../ui.h"
namespace mod { void bleHid() { ui::toast("BLE-HID disabled in build", 1000); } }
#endif
