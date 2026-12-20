// =============================================================================
//  CardOps - streamlined red-team assessment firmware for M5Stack Cardputer-Adv
//
//  AUTHORIZED USE ONLY. Penetration tests under a signed RoE, or CTF/lab systems
//  you own. Active transmit (deauth/LoRa TX), the captive portal, card writes,
//  and HID injection are OFF by default and gated in Settings / per-action.
// =============================================================================
#include <Arduino.h>
#include <M5Cardputer.h>
#include <vector>
#include "config.h"
#include "ui.h"
#include "sdlog.h"
#include "prefs.h"
#include "appcfg.h"
#include "session.h"
#include "rtcclock.h"
#include "netid.h"
#include "modules/modules.h"

RuntimeFlags gFlags;    // defined once (declared extern in config.h)
WifiTarget   gTarget;   // shared target hand-off
volatile uint32_t gCaptureDeadline = 0;   // 0 = no timed auto-stop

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
  M5Cardputer.begin(cfg, true);

  Serial.begin(115200);
  delay(200);
  Serial.println("\n[CardOps] boot v" CARDOPS_VERSION);

  prefs::load();        // NVS first
  appcfg::load();       // /cardops/cardops.ini overrides NVS
  netid::begin();       // install network identity (Samsung profile in stealth)
                        // before any WiFi init, so every radio start inherits it

  M5Cardputer.Display.setRotation(1);
  M5Cardputer.Display.setBrightness(gFlags.brightness);
  M5Cardputer.Display.fillScreen(0x07E0);
  delay(150);
  M5Cardputer.Display.fillScreen(0x0000);
  Serial.println("[CardOps] display up");

  ui::begin();
  splash();
  session::begin();

  if (sdlog::begin()) {
    String p = sdlog::uniquePath("session", "txt");
    sdlog::appendLine(p, String("CardOps v") + CARDOPS_VERSION);
    sdlog::appendLine(p, String("operator=")   + gCfg.op);
    sdlog::appendLine(p, String("engagement=") + gCfg.engagement);
    sdlog::appendLine(p, String("boot=")        + clk::stamp());
  }
  Serial.println("[CardOps] entering menu");
}

// Generic scrolling menu that dispatches to module fns; returns on Back.
static void runMenu(const char* title, std::vector<String> labels,
                    std::vector<void (*)()> fns) {
  for (;;) {
    std::vector<String> m = labels; m.push_back("Back");
    int sel = ui::menu(title, m);
    if (sel < 0 || sel >= (int)fns.size()) return;
    fns[sel]();
    session::flush();   // keep summary.txt current after each module
  }
}

// Low-battery guard: dim + warn once when we cross below threshold on battery.
static void powerWatch() {
  static bool warned = false;
  int b = M5.Power.getBatteryLevel();
  bool chg = M5.Power.isCharging();
  if (b >= 0 && b < 15 && !chg) {
    if (!warned) {
      M5Cardputer.Display.setBrightness(60);
      ui::toast("LOW BATTERY", 1200);
      warned = true;
    }
  } else if (b >= 25 || chg) {
    if (warned) ui::applyTheme();   // restore brightness per active theme
    warned = false;
  }
}

void loop() {
  powerWatch();

  std::vector<String>     cats = {
    "WiFi", "Network", "RF / Sub-GHz", "NFC / RFID", "Bluetooth LE",
#ifdef CARDOPS_BADUSB
    "USB / HID",
#endif
    "System" };

  // Home title carries the engagement operator tag when one is set (so a
  // returning operator can confirm they're logging to the right case).
  String home = "CardOps";
  if (gCfg.op.length() && gCfg.op != "operator")
    home += ":" + gCfg.op.substring(0, 12);

  int c = ui::menu(home.c_str(), cats);
  switch (c) {
    case 0: runMenu("WiFi",
              {"Scan (passive)","Recon / probe","Wardrive (+GPS)","Handshake capture",
               "Packet capture","WIDS deauth watch","Assoc map","Hidden-SSID reveal",
               "Timed capture"},
              {mod::wifiScan, mod::wifiRecon, mod::wardrive, mod::handshakeCapture,
               mod::pktMon, mod::wids, mod::assocMap, mod::hiddenReveal,
               mod::timedCapture}); break;
    case 1: runMenu("Network",
              {"Host discovery","ARP scan","Port scan","Service banners","HTTP fingerprint",
               "TLS certs","SNMP check","Default creds","DHCP / gateway","DNS reverse","mDNS/SSDP/NBNS"},
              {mod::hostDiscovery, mod::arpScan, mod::portScan, mod::serviceBanners, mod::httpFinger,
               mod::tlsGrab, mod::snmpCheck, mod::defaultCreds, mod::dhcpRecon, mod::dnsRecon, mod::mdnsEnum}); break;
    case 2: runMenu("RF / Sub-GHz",
              {"LoRa sweep/sniff","LoRaWAN sniffer","Meshtastic sniff","IR transmit/record","CC1101 SubGHz"},
              {mod::loraRecon, mod::loraWan, mod::meshSniff, mod::irMenu, mod::cc1101Menu}); break;
    case 3: runMenu("NFC / RFID",
              {"RFID / NFC","Mifare key recovery","NFC relay"},
              {mod::rfidNfc, mod::mifareRecover, mod::nfcRelay}); break;
    case 4: runMenu("Bluetooth LE",
              {"BLE scan","GATT enum","BLE-HID (gated)"},
              {mod::bleScan, mod::bleGatt, mod::bleHid}); break;
#ifdef CARDOPS_BADUSB
    case 5: runMenu("USB / HID",
              {"BadUSB payloads","Mass-storage exfil"},
              {mod::badusb, mod::mscExfil}); break;
    case 6: runMenu("System",
              {"Loot browser","Web console","Captive portal","Clone web page","Honeypot AP",
               "Stealth mode","Settings / RoE","Set clock","System info"},
              {mod::loot, mod::webUi, mod::evilPortal, mod::portalClone, mod::honeypot,
               mod::stealthMode, mod::settings, mod::setClock, mod::sysInfo}); break;
#else
    case 5: runMenu("System",
              {"Loot browser","Web console","Captive portal","Clone web page","Honeypot AP",
               "Stealth mode","Settings / RoE","Set clock","System info"},
              {mod::loot, mod::webUi, mod::evilPortal, mod::portalClone, mod::honeypot,
               mod::stealthMode, mod::settings, mod::setClock, mod::sysInfo}); break;
#endif
    default: break;
  }
}
