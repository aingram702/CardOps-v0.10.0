// =============================================================================
//  CardOps - streamlined red-team assessment firmware for M5Stack Cardputer Adv
//
//  AUTHORIZED USE ONLY. This tool is for penetration tests conducted under a
//  signed rules-of-engagement document, or for CTF/lab exercises you own.
//  Active-transmit features (deauth) and the captive portal are OFF by default
//  and must be enabled per-session in Settings.
// =============================================================================
#include <Arduino.h>
#include <M5Cardputer.h>
#include "config.h"
#include "ui.h"
#include "sdlog.h"
#include "prefs.h"
#include "modules/modules.h"

RuntimeFlags gFlags;   // defined once here (declared extern in config.h)

static void splash() {
  auto& d = M5Cardputer.Display;
  d.fillScreen(0x0000);
  d.setTextColor(0x07E0, 0x0000);
  d.setTextSize(2);
  d.setCursor(28, 40); d.print("CardOps");
  d.setTextSize(1);
  d.setTextColor(0xFFFF, 0x0000);
  d.setCursor(28, 66); d.print("v" CARDOPS_VERSION "  assessment kit");
  d.setTextColor(0x8410, 0x0000);
  d.setCursor(10, 100); d.print("Authorized engagements only");
  delay(1200);
}

void setup() {
  auto cfg = M5.config();
  M5Cardputer.begin(cfg, true);     // true = enable keyboard

  // Serial heartbeat (USB-CDC) so `pio device monitor` shows boot progress.
  Serial.begin(115200);
  delay(200);
  Serial.println("\n[CardOps] boot v" CARDOPS_VERSION);

  prefs::load();   // restore engagement rails / channel / brightness from NVS

  // Force the panel on: rotation, saved backlight, cleared framebuffer. If the
  // screen stays black after this, the display/power path is the problem, not
  // the app logic.
  M5Cardputer.Display.setRotation(1);
  M5Cardputer.Display.setBrightness(gFlags.brightness);
  M5Cardputer.Display.fillScreen(0x07E0);      // green: 1-frame "display alive" flash
  delay(150);
  M5Cardputer.Display.fillScreen(0x0000);      // black
  Serial.println("[CardOps] display up");

  ui::begin();
  splash();
  Serial.println("[CardOps] entering menu");

  if (sdlog::begin()) {
    // stamp a session marker so every artifact traces back to an engagement
    String p = sdlog::uniquePath("session", "txt");
    sdlog::appendLine(p, String("CardOps v") + CARDOPS_VERSION);
    sdlog::appendLine(p, String("operator=") + CARDOPS_OPERATOR);
    sdlog::appendLine(p, String("engagement=") + CARDOPS_ENGAGEMENT);
    sdlog::appendLine(p, String("boot_millis=") + millis());
  }
}

void loop() {
  std::vector<String>       labels = {
    "WiFi Scan (passive)", "Recon / probe sniff", "Wardrive (+GPS)",
    "Handshake capture",   "Packet capture",      "Port scan",
    "Captive portal",      "RFID / NFC",          "LoRa (SX1262)",
    "WIDS (deauth watch)", "Loot browser" };
  std::vector<void (*)()>   fns = {
    mod::wifiScan, mod::wifiRecon, mod::wardrive, mod::handshakeCapture,
    mod::pktMon,   mod::portScan,  mod::evilPortal, mod::rfidNfc,
    mod::loraRecon, mod::wids,     mod::loot };

#ifdef CARDOPS_BADUSB
  labels.push_back("BadUSB (HID)");  fns.push_back(mod::badusb);
#endif
  labels.push_back("Settings / RoE"); fns.push_back(mod::settings);
  labels.push_back("System info");    fns.push_back(mod::sysInfo);

  int sel = ui::menu("CardOps", labels);
  if (sel >= 0 && sel < (int)fns.size()) fns[sel]();   // -1 (Back): just redraw
}
