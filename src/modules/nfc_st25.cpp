// =============================================================================
//  nfc_st25.cpp - NFC Universal Unit (ST25R3916 @0x50) backend.
//
//  The ST25R3916 is a full NFC front end (not MFRC522-compatible), driven by
//  M5's M5Unit-NFC library. It adds TAG EMULATION over the RFID2's read/write.
//
//  *** API NOTE ***  M5Unit-NFC's Arduino surface (m5::unit::UnitNFC /
//  m5::nfc::NFCLayerA / EmulationLayerA) is newer than the rock-solid MFRC522
//  API. The init/manager pattern below follows M5Stack's published example; the
//  read/emulate calls are the integration points to confirm against the version
//  you install (they're flagged "VERIFY"). If this file won't compile, build
//  with -DCARDOPS_WITH_ST25R3916=0 for a clean RFID2 + LoRa image, then re-enable
//  once the method names match your M5Unit-NFC version.
// =============================================================================
#include "../config.h"

#if CARDOPS_WITH_ST25R3916

#include "../ui.h"
#include "../sdlog.h"
#include <Wire.h>
#include <M5UnitUnified.h>     // VERIFY: header for the M5Unit-NFC unified driver

namespace mod {
namespace st25 {
// gFlags is the global declared in config.h (defined in main.cpp).

static m5::unit::UnitUnified Units;
static m5::unit::UnitNFC     unit;
static m5::nfc::NFCLayerA     nfcA{unit};
static m5::nfc::EmulationLayerA emuA{unit};
static bool s_ready = false;

static String hex(const uint8_t* b, int n) {
  String s; char t[4];
  for (int i = 0; i < n; ++i) { snprintf(t, sizeof(t), "%02X", b[i]); s += t; }
  return s;
}

bool present() {
  Wire.begin(PORTA_SDA, PORTA_SCL, 400000);
  Wire.beginTransmission(NFC_UNIV_ADDR);
  return Wire.endTransmission() == 0;
}

static bool ensureReady() {
  if (s_ready) return true;
  Wire.begin(PORTA_SDA, PORTA_SCL, 400000);
  // M5Stack documented init pattern for Unit NFC:
  s_ready = Units.add(unit, Wire) && Units.begin();
  return s_ready;
}

// ----- read ISO14443-A UID in a loop ----------------------------------------
static void readUid() {
  if (!ensureReady()) { ui::toast("ST25 init fail", 1200); return; }
  String path = sdlog::uniquePath("nfc_uid", "csv");
  sdlog::appendLine(path, "time_ms,uid,sak,atqa");

  ui::LogPane pane("NFC: read UID");
  pane.push("tap a tag...");
  String last;
  for (;;) {
    if (pane.pumpExit()) break;
    Units.update();

    // VERIFY against M5Unit-NFC: poll NFC-A and pull the collision-resolved tag.
    m5::nfc::NFCLayerA::Data_t tag;
    if (nfcA.existsTypeA() && nfcA.readTypeA(tag)) {
      String uid = hex(tag.nfcId(), tag.nfcIdLength());
      if (uid != last) {
        last = uid;
        sdlog::appendLine(path, String(millis()) + "," + uid + "," +
                                hex(&tag.sak, 1) + "," + hex(tag.atqa, 2));
        pane.push(uid);
      }
    }
    delay(60);
  }
}

// ----- emulate a captured NFC-A UID (gated) ---------------------------------
static void emulate() {
  if (!gFlags.allowActive) {
    ui::confirm("Blocked", "Enable Active TX", "in Settings (RoE).");
    return;
  }
  String uidHex = ui::textInput("Emulate UID hex (8)");
  if (uidHex.length() < 8) { ui::toast("need >= 4 bytes", 1000); return; }
  if (!ui::confirm("Emulate tag?", "device acts as a card", "authorized SE only")) return;
  if (!ensureReady()) { ui::toast("ST25 init fail", 1200); return; }

  uint8_t uid[10]; int n = uidHex.length() / 2;
  if (n > 10) n = 10;
  for (int i = 0; i < n; ++i)
    uid[i] = strtol(uidHex.substring(i*2, i*2+2).c_str(), nullptr, 16);

  // VERIFY against M5Unit-NFC EmulationLayerA API:
  emuA.setUid(uid, n);           // configure emulated NFC-A identity
  emuA.start();                  // begin presenting the tag

  ui::LogPane pane("NFC: EMULATE");
  pane.push("UID " + hex(uid, n));
  pane.push("presenting tag...");
  while (!pane.pumpExit()) { Units.update(); delay(30); }
  emuA.stop();
  ui::toast("emulation stopped", 900);
}

void interactive() {
  for (;;) {
    int s = ui::menu("NFC Universal (ST25R3916)", {
      "Read UID (loop)", "Emulate UID (gated)", "Back" });
    if (s == 0) readUid();
    else if (s == 1) emulate();
    else return;
  }
}

}  // namespace st25
}  // namespace mod

#endif  // CARDOPS_WITH_ST25R3916
