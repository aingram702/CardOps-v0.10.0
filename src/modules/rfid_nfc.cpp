// =============================================================================
//  rfid_nfc.cpp - 13.56 MHz badge assessment.
//
//  Backends (auto-detected on Port A I2C):
//    * Unit RFID2  (WS1850S @0x28) - MFRC522-compatible. Full Mifare Classic
//      read / sector dump with a default-key dictionary, block write + UID
//      clone to a magic card (gated).
//    * NFC Universal Unit (ST25R3916 @0x50) - richer front end incl. tag
//      EMULATION. Handled in nfc_st25.cpp (see CARDOPS_WITH_ST25R3916).
//
//  *** RoE NOTE ***  Reading badges is passive. Writing/cloning a card and
//  emulating a captured UID are active and only legitimate for authorized
//  physical-access assessments; both are gated behind gFlags.allowActive with a
//  per-action confirm. Cloning typically needs a "magic"/gen1a Mifare card.
// =============================================================================
#include "modules.h"
#include "../ui.h"
#include "../sdlog.h"
#include "../config.h"
#include "../rtcclock.h"
#include "../session.h"
#include <Wire.h>
#include <SD.h>
#include <array>
#include <vector>
#include <MFRC522_I2C.h>

#define UID_LIB  LOG_ROOT "/uid_library.csv"

namespace mod {

#if CARDOPS_WITH_ST25R3916
namespace st25 { bool present(); void interactive(); }   // nfc_st25.cpp
#endif

// Common Mifare Classic keys (A/B), seeded; merged with /cardops/keys.txt.
static const uint8_t kBuiltinKeys[][6] = {
  {0xFF,0xFF,0xFF,0xFF,0xFF,0xFF}, {0x00,0x00,0x00,0x00,0x00,0x00},
  {0xA0,0xA1,0xA2,0xA3,0xA4,0xA5}, {0xD3,0xF7,0xD3,0xF7,0xD3,0xF7},
  {0xB0,0xB1,0xB2,0xB3,0xB4,0xB5}, {0x4D,0x3A,0x99,0xC3,0x51,0xDD},
  {0x1A,0x98,0x2C,0x7E,0x45,0x9A}, {0xAA,0xBB,0xCC,0xDD,0xEE,0xFF},
  {0x71,0x4C,0x5C,0x88,0x6E,0x97}, {0x58,0x7E,0xE5,0xF9,0x35,0x0F},
};
static const int kBuiltinN = sizeof(kBuiltinKeys) / sizeof(kBuiltinKeys[0]);

static std::vector<std::array<uint8_t, 6>> g_keys;

// Seed the key list with the built-ins, then append any keys from KEYS_FILE
// (one 12-hex-char key per line). Call once before a dump/clone.
static void loadKeys() {
  g_keys.clear();
  for (int i = 0; i < kBuiltinN; ++i) {
    std::array<uint8_t, 6> a; memcpy(a.data(), kBuiltinKeys[i], 6);
    g_keys.push_back(a);
  }
  if (sdlog::begin()) {
    File f = SD.open(KEYS_FILE, FILE_READ);
    if (f) {
      while (f.available()) {
        String line = f.readStringUntil('\n'); line.trim();
        if (line.length() < 12) continue;
        std::array<uint8_t, 6> a;
        for (int i = 0; i < 6; ++i)
          a[i] = strtol(line.substring(i * 2, i * 2 + 2).c_str(), nullptr, 16);
        g_keys.push_back(a);
      }
      f.close();
    }
  }
}
static int            keyCount()      { return (int)g_keys.size(); }
static const uint8_t* keyAt(int i)    { return g_keys[i].data(); }

static MFRC522_I2C mfrc(RFID2_ADDR, -1);   // reset pin not wired

static String hex(const uint8_t* b, int n) {
  String s; char t[4];
  for (int i = 0; i < n; ++i) { snprintf(t, sizeof(t), "%02X", b[i]); s += t; }
  return s;
}

static const char* classicType(uint8_t sak) {
  if (sak == 0x08) return "MIFARE 1K";
  if (sak == 0x18) return "MIFARE 4K";
  if (sak == 0x09) return "MIFARE Mini";
  if (sak == 0x00) return "Ultralight/NTAG";
  if (sak == 0x20) return "DESFire/EV1";
  return "ISO14443A";
}

static bool pollCard() {
  return mfrc.PICC_IsNewCardPresent() && mfrc.PICC_ReadCardSerial();
}

// ----- read loop: show UID/SAK/type, log every distinct card ----------------
static void readUid() {
  String path = sdlog::beginCsv("badges", "badges", "time,uid,sak,type");
  ui::LogPane pane("RFID2: read");
  pane.push("tap a card...");
  String last;
  for (;;) {
    if (pane.pumpExit()) break;
    if (pollCard()) {
      String uid = hex(mfrc.uid.uidByte, mfrc.uid.size);
      if (uid != last) {
        last = uid;
        const char* t = classicType(mfrc.uid.sak);
        sdlog::appendLine(path, clk::stamp() + "," + uid + "," + hex(&mfrc.uid.sak, 1) + "," + t);
        sdlog::appendLine(UID_LIB, uid + "," + t + "," + clk::stamp());   // persistent library
        session::bump("badges");
        pane.push(uid + " " + t);
      }
      mfrc.PICC_HaltA();
      mfrc.PCD_StopCrypto1();
    }
    delay(80);
  }
}

// Library of previously captured UIDs; pick one and clone it to a magic card.
static void uidLibrary() {
  if (!sdlog::begin() || !SD.exists(UID_LIB)) { ui::toast("library empty", 900); return; }
  std::vector<String> uids, labels;
  File f = SD.open(UID_LIB, FILE_READ);
  while (f && f.available() && uids.size() < 64) {
    String line = f.readStringUntil('\n'); line.trim();
    if (line.isEmpty()) continue;
    int c1 = line.indexOf(',');
    String uid = c1 < 0 ? line : line.substring(0, c1);
    uids.push_back(uid);
    labels.push_back(uid + "  " + (c1 < 0 ? "" : line.substring(c1 + 1, line.indexOf(',', c1 + 1))));
  }
  if (f) f.close();
  if (uids.empty()) { ui::toast("library empty", 900); return; }

  std::vector<String> menu = labels; menu.push_back("Back");
  int s = ui::menu("UID library", menu);
  if (s < 0 || s >= (int)uids.size()) return;
  if (!gFlags.allowActive) { ui::confirm("Blocked","Enable Active TX","in Settings (RoE)."); return; }
  String uid = uids[s];
  if (uid.length() != 8) { ui::toast("need 4-byte UID", 1000); return; }
  if (!ui::confirm("Clone to magic?", uid.c_str(), "gen1a card required")) return;

  uint8_t b0[16] = {0};
  for (int i = 0; i < 4; ++i) b0[i] = strtol(uid.substring(i*2, i*2+2).c_str(), nullptr, 16);
  b0[4] = b0[0]^b0[1]^b0[2]^b0[3]; b0[5] = 0x08; b0[6] = 0x04; b0[7] = 0x00;
  ui::toast("tap magic card", 400);
  uint32_t t0 = millis();
  while (!pollCard()) { if (millis()-t0>8000){ui::toast("no card",900);return;} delay(60); }
  MFRC522_I2C::MIFARE_Key key; memcpy(key.keyByte, keyAt(0), 6);
  bool ok = false;
  if (mfrc.PCD_Authenticate(MFRC522_I2C::PICC_CMD_MF_AUTH_KEY_A, 0, &key, &mfrc.uid) == 0)
    ok = (mfrc.MIFARE_Write(0, b0, 16) == 0);
  mfrc.PICC_HaltA(); mfrc.PCD_StopCrypto1();
  ui::toast(ok ? "clone OK" : "clone FAIL (gen1a?)", 1200);
}

// ----- full Mifare Classic sector dump with key dictionary ------------------
static void dumpClassic() {
  ui::header("RFID2: dump");
  ui::toast("tap & hold card", 400);
  uint32_t t0 = millis();
  while (!pollCard()) { if (ui::readKey() == KEY_BACK) return; if (millis()-t0>8000){ui::toast("no card",900);return;} delay(60); }

  String uid = hex(mfrc.uid.uidByte, mfrc.uid.size);
  int sectors = (mfrc.uid.sak == 0x18) ? 40 : 16;   // 4K vs 1K
  String path = sdlog::uniquePath("dump", "txt");
  sdlog::appendLine(path, "UID " + uid + "  SAK " + hex(&mfrc.uid.sak,1) +
                          "  " + classicType(mfrc.uid.sak));

  ui::LogPane pane("Dump " + uid.substring(0,8));
  int okBlocks = 0, deadSectors = 0;

  for (int s = 0; s < sectors; ++s) {
    int firstBlk = (s < 32) ? s * 4 : 128 + (s - 32) * 16;
    int nBlk     = (s < 32) ? 4 : 16;
    int trailer  = firstBlk + nBlk - 1;

    // find a working key (A then B) for this sector from the dictionary
    int usedKey = -1; bool keyB = false;
    MFRC522_I2C::MIFARE_Key key;
    for (int k = 0; k < keyCount() && usedKey < 0; ++k) {
      memcpy(key.keyByte, keyAt(k), 6);
      if (mfrc.PCD_Authenticate(MFRC522_I2C::PICC_CMD_MF_AUTH_KEY_A,
                                trailer, &key, &mfrc.uid) == 0) { usedKey = k; break; }
      mfrc.PCD_StopCrypto1();
      if (!pollCard()) { s = sectors; break; }   // card gone
      if (mfrc.PCD_Authenticate(MFRC522_I2C::PICC_CMD_MF_AUTH_KEY_B,
                                trailer, &key, &mfrc.uid) == 0) { usedKey = k; keyB = true; break; }
      mfrc.PCD_StopCrypto1();
    }
    if (usedKey < 0) {
      deadSectors++;
      sdlog::appendLine(path, "sector " + String(s) + ": NO KEY");
      continue;
    }
    sdlog::appendLine(path, "sector " + String(s) + " key" + (keyB?"B ":"A ") +
                            hex(keyAt(usedKey), 6));
    for (int b = firstBlk; b <= trailer; ++b) {
      uint8_t buf[18]; uint8_t sz = sizeof(buf);
      if (mfrc.MIFARE_Read(b, buf, &sz) == 0) {
        sdlog::appendLine(path, "  b" + String(b) + " " + hex(buf, 16));
        okBlocks++;
      } else {
        sdlog::appendLine(path, "  b" + String(b) + " READ FAIL");
      }
    }
    mfrc.PCD_StopCrypto1();
    pane.push("sec " + String(s) + " ok");
    pane.status("blk:" + String(okBlocks) + " nokey:" + String(deadSectors) + "  `=back");
    if (ui::readKey() == KEY_BACK) break;
  }
  mfrc.PICC_HaltA(); mfrc.PCD_StopCrypto1();
  pane.push("saved -> " + path);
  while (!pane.pumpExit()) delay(20);
}

// ----- write a single block (gated) -----------------------------------------
static void writeBlock() {
  if (!gFlags.allowActive) { ui::confirm("Blocked","Enable Active TX","in Settings (RoE)."); return; }
  String bs = ui::textInput("Block # (dec)");
  if (bs.isEmpty()) return;
  int blk = bs.toInt();
  String hx = ui::textInput("16 bytes hex (32 chars)");
  if (hx.length() != 32) { ui::toast("need 32 hex", 1000); return; }
  uint8_t data[16];
  for (int i = 0; i < 16; ++i) data[i] = strtol(hx.substring(i*2, i*2+2).c_str(), nullptr, 16);

  if (!ui::confirm("Write block?", ("blk " + String(blk)).c_str(), "modifies the card")) return;
  ui::toast("tap card", 400);
  uint32_t t0 = millis();
  while (!pollCard()) { if (millis()-t0>8000){ui::toast("no card",900);return;} delay(60); }

  int trailer = (blk / 4) * 4 + 3;
  MFRC522_I2C::MIFARE_Key key;
  bool authed = false;
  for (int k = 0; k < keyCount(); ++k) {
    memcpy(key.keyByte, keyAt(k), 6);
    if (mfrc.PCD_Authenticate(MFRC522_I2C::PICC_CMD_MF_AUTH_KEY_A, trailer, &key, &mfrc.uid) == 0) { authed = true; break; }
    mfrc.PCD_StopCrypto1(); pollCard();
  }
  if (!authed) { ui::toast("auth failed", 1000); mfrc.PCD_StopCrypto1(); return; }
  bool ok = (mfrc.MIFARE_Write(blk, data, 16) == 0);
  mfrc.PICC_HaltA(); mfrc.PCD_StopCrypto1();
  ui::toast(ok ? "write OK" : "write FAIL", 1100);
}

// ----- clone UID to a gen1a "magic" card (block 0 write, gated) -------------
static void cloneUid() {
  if (!gFlags.allowActive) { ui::confirm("Blocked","Enable Active TX","in Settings (RoE)."); return; }
  String src = ui::textInput("Source UID hex (8)");
  if (src.length() != 8) { ui::toast("need 4-byte UID", 1000); return; }
  if (!ui::confirm("Clone to magic?","writes block 0","gen1a card required")) return;

  uint8_t b0[16] = {0};
  for (int i = 0; i < 4; ++i) b0[i] = strtol(src.substring(i*2,i*2+2).c_str(), nullptr, 16);
  b0[4] = b0[0]^b0[1]^b0[2]^b0[3];                 // BCC
  b0[5] = 0x08;                                    // SAK (1K)
  b0[6] = 0x04; b0[7] = 0x00;                      // ATQA

  ui::toast("tap magic card", 400);
  uint32_t t0 = millis();
  while (!pollCard()) { if (millis()-t0>8000){ui::toast("no card",900);return;} delay(60); }
  MFRC522_I2C::MIFARE_Key key; memcpy(key.keyByte, keyAt(0), 6);
  bool ok = false;
  if (mfrc.PCD_Authenticate(MFRC522_I2C::PICC_CMD_MF_AUTH_KEY_A, 0, &key, &mfrc.uid) == 0)
    ok = (mfrc.MIFARE_Write(0, b0, 16) == 0);
  mfrc.PICC_HaltA(); mfrc.PCD_StopCrypto1();
  ui::toast(ok ? "clone OK" : "clone FAIL (gen1a?)", 1200);
}

// ----- full 1K clone: read all sectors -> write to a blank/magic card -------
static void cloneFull() {
  if (!gFlags.allowActive) { ui::confirm("Blocked","Enable Active TX","in Settings (RoE)."); return; }
  if (!ui::confirm("Full clone (1K)?","read source, write magic","gen1a card for block 0")) return;

  // 1) read the source card fully into RAM
  ui::toast("tap SOURCE card", 500);
  uint32_t t0 = millis();
  while (!pollCard()) { if (millis()-t0>8000){ui::toast("no card",900);return;} delay(60); }
  if (mfrc.uid.sak == 0x18) { ui::toast("4K: clone is 1K only", 1400); }

  uint8_t img[64][16];
  bool have[64] = {false};
  ui::LogPane pane("Clone: reading");
  for (int s = 0; s < 16; ++s) {
    int first = s * 4, trailer = first + 3, usedKey = -1;
    MFRC522_I2C::MIFARE_Key key;
    for (int k = 0; k < keyCount() && usedKey < 0; ++k) {
      memcpy(key.keyByte, keyAt(k), 6);
      if (mfrc.PCD_Authenticate(MFRC522_I2C::PICC_CMD_MF_AUTH_KEY_A, trailer, &key, &mfrc.uid) == 0) usedKey = k;
      else { mfrc.PCD_StopCrypto1(); if (!pollCard()) { s = 16; break; } }
    }
    if (usedKey < 0) { pane.push("sec " + String(s) + " no key"); continue; }
    for (int b = first; b <= trailer; ++b) {
      uint8_t buf[18]; uint8_t sz = sizeof(buf);
      if (mfrc.MIFARE_Read(b, buf, &sz) == 0) { memcpy(img[b], buf, 16); have[b] = true; }
    }
    mfrc.PCD_StopCrypto1();
    pane.status("read sec " + String(s + 1) + "/16");
  }
  mfrc.PICC_HaltA(); mfrc.PCD_StopCrypto1();

  // 2) write to the destination (blank magic: default key FF on every sector)
  if (!ui::confirm("Place MAGIC card","ENTER to write","` to abort")) return;
  t0 = millis();
  while (!pollCard()) { if (millis()-t0>8000){ui::toast("no dest",900);return;} delay(60); }

  MFRC522_I2C::MIFARE_Key ff; memset(ff.keyByte, 0xFF, 6);
  int wrote = 0, failed = 0;
  ui::LogPane wp("Clone: writing");
  for (int s = 0; s < 16; ++s) {
    int first = s * 4, trailer = first + 3;
    bool auth = (mfrc.PCD_Authenticate(MFRC522_I2C::PICC_CMD_MF_AUTH_KEY_A, trailer, &ff, &mfrc.uid) == 0);
    if (!auth) { mfrc.PCD_StopCrypto1(); if (!pollCard()) break; failed += 4; continue; }
    for (int b = first; b <= trailer; ++b) {
      if (!have[b]) continue;
      if (b == 0) {   // manufacturer block: only gen1a magic accepts this
        if (mfrc.MIFARE_Write(0, img[0], 16) == 0) wrote++; else failed++;
      } else {
        if (mfrc.MIFARE_Write(b, img[b], 16) == 0) wrote++; else failed++;
      }
    }
    mfrc.PCD_StopCrypto1();
    wp.status("sec " + String(s + 1) + "/16 w:" + String(wrote) + " f:" + String(failed));
  }
  mfrc.PICC_HaltA(); mfrc.PCD_StopCrypto1();
  wp.push("done w:" + String(wrote) + " f:" + String(failed));
  while (!wp.pumpExit()) delay(20);
}

// Exhaustive dictionary key recovery across all sectors (A & B), with a
// per-sector key map and an offline hand-off file for sectors the dictionary
// can't open.
//
// NOTE: a true on-device crypto1 *nested/darkside* crack is not implemented —
// the RFID2's high-level library doesn't expose the raw nonce transceive those
// attacks need. This recovers every dictionary/default key (what most access
// badges actually use) and records the unknown sectors for an offline attack
// (Proxmark/mfoc/mfkey) or a hardware sniffer.
void mifareRecover() {
  Wire.begin(PORTA_SDA, PORTA_SCL);
  mfrc.PCD_Init();
  loadKeys();
  ui::toast("tap & hold card", 400);
  uint32_t t0 = millis();
  while (!pollCard()) { if (ui::readKey() == KEY_BACK) return; if (millis()-t0>8000){ui::toast("no card",900);return;} delay(60); }

  String uid = hex(mfrc.uid.uidByte, mfrc.uid.size);
  int sectors = (mfrc.uid.sak == 0x18) ? 40 : 16;
  String path = sdlog::uniquePath("recover", "txt");
  sdlog::appendLine(path, "UID " + uid + "  " + classicType(mfrc.uid.sak));
  sdlog::appendLine(path, "sector,keyA,keyB");

  ui::LogPane pane("Key recovery");
  int known = 0, unknown = 0; String unknownList;
  for (int s = 0; s < sectors; ++s) {
    int first = (s < 32) ? s * 4 : 128 + (s - 32) * 16;
    int nBlk  = (s < 32) ? 4 : 16;
    int trailer = first + nBlk - 1;
    String kA = "?", kB = "?";
    for (int k = 0; k < keyCount(); ++k) {
      MFRC522_I2C::MIFARE_Key key; memcpy(key.keyByte, keyAt(k), 6);
      if (kA == "?" && mfrc.PCD_Authenticate(MFRC522_I2C::PICC_CMD_MF_AUTH_KEY_A, trailer, &key, &mfrc.uid) == 0)
        kA = hex(keyAt(k), 6);
      mfrc.PCD_StopCrypto1(); if (!pollCard()) { s = sectors; break; }
      if (kB == "?" && mfrc.PCD_Authenticate(MFRC522_I2C::PICC_CMD_MF_AUTH_KEY_B, trailer, &key, &mfrc.uid) == 0)
        kB = hex(keyAt(k), 6);
      mfrc.PCD_StopCrypto1(); if (!pollCard()) { s = sectors; break; }
      if (kA != "?" && kB != "?") break;
    }
    sdlog::appendLine(path, String(s) + "," + kA + "," + kB);
    if (kA != "?" || kB != "?") known++; else { unknown++; unknownList += String(s) + " "; }
    pane.status("sec " + String(s + 1) + "/" + sectors + " known:" + String(known));
  }
  mfrc.PICC_HaltA(); mfrc.PCD_StopCrypto1();
  if (unknown) {
    sdlog::appendLine(path, "unknown_sectors=" + unknownList);
    sdlog::appendLine(path, "note=unknown sectors need an offline crypto1 attack (Proxmark/mfoc)");
  }
  session::bump("recover_cards");
  pane.push("recovered " + String(known) + "/" + String(sectors) + " sectors");
  pane.push(unknown ? (String(unknown) + " need offline attack") : "all keys found");
  while (!pane.pumpExit()) delay(20);
}

// ----- NTAG / Ultralight: read all pages, write a page, PWD_AUTH -----------
static void ntagMenu() {
  for (;;) {
    int s = ui::menu("NTAG / Ultralight", {
      "Read all pages", "Write page (gated)", "PWD auth (gated)", "Back" });
    if (s == 3 || s < 0) return;

    ui::toast("tap NTAG/UL card", 400);
    uint32_t t0 = millis();
    while (!pollCard()) { if (ui::readKey() == KEY_BACK) break; if (millis()-t0>8000){ui::toast("no card",900);return;} delay(60); }

    if (s == 0) {   // read: MIFARE_Read returns 16 bytes (4 pages) per call
      String path = sdlog::uniquePath("ntag", "txt");
      sdlog::appendLine(path, "UID " + hex(mfrc.uid.uidByte, mfrc.uid.size));
      ui::LogPane pane("NTAG dump");
      for (int page = 0; page < 135; page += 4) {
        uint8_t buf[18]; uint8_t sz = sizeof(buf);
        if (mfrc.MIFARE_Read(page, buf, &sz) != 0) break;
        for (int i = 0; i < 4; ++i)
          sdlog::appendLine(path, "p" + String(page + i) + " " + hex(buf + i * 4, 4));
        pane.status("pages 0.." + String(page + 3));
      }
      mfrc.PICC_HaltA();
      pane.push("saved ntag.txt");
      while (!pane.pumpExit()) delay(20);
    }
#if CARDOPS_WITH_NTAG
    else if (s == 1) {   // write a 4-byte page
      if (!gFlags.allowActive) { ui::confirm("Blocked","Enable Active TX","in Settings."); mfrc.PICC_HaltA(); continue; }
      String ps = ui::textInput("Page # (dec)"); if (ps.isEmpty()) { mfrc.PICC_HaltA(); continue; }
      String hx = ui::textInput("4 bytes hex (8 chars)");
      if (hx.length() != 8) { ui::toast("need 8 hex", 1000); mfrc.PICC_HaltA(); continue; }
      uint8_t d[4]; for (int i = 0; i < 4; ++i) d[i] = strtol(hx.substring(i*2,i*2+2).c_str(), nullptr, 16);
      bool ok = (mfrc.MIFARE_Ultralight_Write(ps.toInt(), d, 4) == 0);
      mfrc.PICC_HaltA();
      ui::toast(ok ? "write OK" : "write FAIL", 1100);
    }
    else if (s == 2) {   // NTAG21x PWD_AUTH (cmd 0x1B + 4-byte pwd)
      if (!gFlags.allowActive) { ui::confirm("Blocked","Enable Active TX","in Settings."); mfrc.PICC_HaltA(); continue; }
      String hx = ui::textInput("PWD hex (8 chars)", "FFFFFFFF");
      if (hx.length() != 8) { ui::toast("need 8 hex", 1000); mfrc.PICC_HaltA(); continue; }
      uint8_t cmd[5]; cmd[0] = 0x1B;
      for (int i = 0; i < 4; ++i) cmd[1 + i] = strtol(hx.substring(i*2,i*2+2).c_str(), nullptr, 16);
      uint8_t back[4]; uint8_t bl = sizeof(back);
      byte st = mfrc.PCD_TransceiveData(cmd, 5, back, &bl);
      mfrc.PICC_HaltA();
      String m = (st == 0) ? ("PACK: " + hex(back, 2)) : String("auth failed");
      ui::toast(m.c_str(), 1300);
    }
#else
    else if (s == 1 || s == 2) ui::confirm("NTAG w/pwd off", "set CARDOPS_WITH_NTAG=1", "to enable");
#endif
  }
}

// ----- NFC relay (store-and-replay). True live relay needs two readers + a
// link; with one RFID2 this is capture -> clone/emulate. -----------------
void nfcRelay() {
  Wire.begin(PORTA_SDA, PORTA_SCL);
  mfrc.PCD_Init();
  loadKeys();
  ui::toast("tap SOURCE card", 400);
  uint32_t t0 = millis();
  while (!pollCard()) { if (ui::readKey() == KEY_BACK) return; if (millis()-t0>8000){ui::toast("no card",900);return;} delay(60); }
  String uid = hex(mfrc.uid.uidByte, mfrc.uid.size);
  mfrc.PICC_HaltA();
  sdlog::appendLine(LOG_ROOT "/relay.csv", clk::stamp() + "," + uid);

  ui::LogPane pane("NFC relay");
  pane.push("captured " + uid);
  pane.push("(live relay needs 2 readers)");
  if (uid.length() == 8 && gFlags.allowActive &&
      ui::confirm("Replay to magic?", uid.c_str(), "clones UID to gen1a")) {
    uint8_t b0[16] = {0};
    for (int i = 0; i < 4; ++i) b0[i] = strtol(uid.substring(i*2,i*2+2).c_str(), nullptr, 16);
    b0[4] = b0[0]^b0[1]^b0[2]^b0[3]; b0[5] = 0x08; b0[6] = 0x04; b0[7] = 0x00;
    ui::toast("tap magic card", 400);
    t0 = millis();
    while (!pollCard()) { if (millis()-t0>8000){ui::toast("no card",900);return;} delay(60); }
    MFRC522_I2C::MIFARE_Key key; memcpy(key.keyByte, keyAt(0), 6);
    bool ok = false;
    if (mfrc.PCD_Authenticate(MFRC522_I2C::PICC_CMD_MF_AUTH_KEY_A, 0, &key, &mfrc.uid) == 0)
      ok = (mfrc.MIFARE_Write(0, b0, 16) == 0);
    mfrc.PICC_HaltA(); mfrc.PCD_StopCrypto1();
    pane.push(ok ? "replayed to card" : "replay FAIL (gen1a?)");
  }
  session::bump("nfc_relay");
  pane.status("`=back");
  while (!pane.pumpExit()) delay(20);
}

static void rfid2Menu() {
  Wire.begin(PORTA_SDA, PORTA_SCL);
  mfrc.PCD_Init();
  loadKeys();   // built-in dict + /cardops/keys.txt
  for (;;) {
    int s = ui::menu("Unit RFID2 (WS1850S)", {
      "Read UID (loop)", "Dump Mifare Classic",
      "Write block (gated)", "Clone UID only (gated)",
      "Clone FULL 1K (gated)", "UID library (gated)", "NTAG / Ultralight",
      String("Keys loaded: ") + keyCount(), "Back" });
    switch (s) {
      case 0: readUid();     break;
      case 1: dumpClassic(); break;
      case 2: writeBlock();  break;
      case 3: cloneUid();    break;
      case 4: cloneFull();   break;
      case 5: uidLibrary();  break;
      case 6: ntagMenu();    break;
      case 7: loadKeys(); ui::toast(("keys: " + String(keyCount())).c_str(), 800); break;
      default: return;
    }
  }
}

// ---- top-level: detect which reader is on Port A and dispatch --------------
static bool i2cPresent(uint8_t addr) {
  Wire.begin(PORTA_SDA, PORTA_SCL);
  Wire.beginTransmission(addr);
  return Wire.endTransmission() == 0;
}

void rfidNfc() {
  bool haveRfid2 = i2cPresent(RFID2_ADDR);
#if CARDOPS_WITH_ST25R3916
  bool haveNfc = st25::present();
#else
  bool haveNfc = false;
#endif

  if (!haveRfid2 && !haveNfc) {
    ui::confirm("No reader", "Connect RFID2 (0x28) or",
                "NFC Unit (0x50) to Port A");
    return;
  }
  // If both somehow answer, let the operator pick; else go straight in.
  if (haveRfid2 && !haveNfc) { rfid2Menu(); return; }
#if CARDOPS_WITH_ST25R3916
  if (haveNfc && !haveRfid2) { st25::interactive(); return; }
  int s = ui::menu("Pick reader", { "Unit RFID2 (0x28)", "NFC Universal (0x50)", "Back" });
  if (s == 0) rfid2Menu();
  else if (s == 1) st25::interactive();
#else
  rfid2Menu();
#endif
}

}  // namespace mod
