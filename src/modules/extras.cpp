// =============================================================================
//  extras.cpp - wardrive, settings (engagement rails), and system info.
// =============================================================================
#include "modules.h"
#include "../ui.h"
#include "../sdlog.h"
#include "../config.h"
#include <WiFi.h>
#include <esp_wifi.h>
#include <M5Cardputer.h>
#include "../prefs.h"
#include "../gps.h"
#include "../rtcclock.h"

namespace mod {

// ---------------------------------------------------------------------------
//  Wardrive: repeated passive AP scans -> WiGLE-compatible CSV, tagged with the
//  shared GPS fix (Cap LoRa-1262 GNSS) when available. No fix -> blank lat/lon,
//  still a useful presence survey.
// ---------------------------------------------------------------------------
void wardrive() {
  gps::begin();
  WiFi.mode(WIFI_STA); WiFi.disconnect(true, true);

  String path = sdlog::uniquePath("wardrive", "csv");
  // WiGLE pre-header + column header
  sdlog::appendLine(path, "WigleWifi-1.4,appRelease=CardOps,model=CardputerAdv");
  sdlog::appendLine(path, "MAC,SSID,AuthMode,FirstSeen,Channel,RSSI,CurrentLatitude,CurrentLongitude,AltitudeMeters,AccuracyMeters,Type");

  ui::LogPane pane("Wardrive");
  uint32_t seen = 0;

  for (;;) {
    if (pane.pumpExit()) break;
    gps::update();

    int n = WiFi.scanNetworks(false, true);
    gps::update();
    for (int i = 0; i < n; ++i) {
      String row = WiFi.BSSIDstr(i) + ",\"" +
                   (WiFi.SSID(i).length() ? WiFi.SSID(i) : String("")) + "\"," +
                   "[" + String((int)WiFi.encryptionType(i)) + "]," +
                   String(millis()) + "," + String(WiFi.channel(i)) + "," +
                   String(WiFi.RSSI(i)) + "," + gps::csv() + ",0,10,WIFI";
      sdlog::appendLine(path, row);
      seen++;
    }
    WiFi.scanDelete();
    pane.status((gps::hasFix() ? "FIX " + String(gps::sats()) + "sat " : "no-gps ") +
                "aps:" + String(seen) + "  `=back");
    pane.push(String(n) + " aps this pass");
    delay(50);
  }
  ui::toast("wardrive.csv saved", 900);
}

// ---------------------------------------------------------------------------
//  Settings: toggle the engagement rails and channel lock at runtime.
// ---------------------------------------------------------------------------
void settings() {
  for (;;) {
    std::vector<String> items = {
      String("Active TX (deauth): ") + (gFlags.allowActive ? "ON" : "off"),
      String("Captive portal: ")     + (gFlags.allowPortal ? "ON" : "off"),
      String("Channel lock: ")       + (gFlags.fixedChannel ? String(gFlags.fixedChannel) : String("hop")),
      String("Brightness: ")         + gFlags.brightness,
      "Back" };
    int s = ui::menu("Settings / RoE", items);
    if (s < 0 || s == 4) return;
    if (s == 0) {
      if (!gFlags.allowActive)
        gFlags.allowActive = ui::confirm("Enable Active TX",
                                         "Allows deauth (DoS).",
                                         "In-scope targets only.");
      else gFlags.allowActive = false;
    } else if (s == 1) {
      if (!gFlags.allowPortal)
        gFlags.allowPortal = ui::confirm("Enable portal",
                                         "Rogue AP + cred capture.",
                                         "Authorized SE only.");
      else gFlags.allowPortal = false;
    } else if (s == 2) {
      gFlags.fixedChannel = (gFlags.fixedChannel + 1) % 14;  // 0=hop,1..13
    } else if (s == 3) {
      // cycle 60 -> 120 -> 180 -> 255 -> 60
      uint8_t b = gFlags.brightness;
      gFlags.brightness = (b >= 255) ? 60 : (b >= 180 ? 255 : (b >= 120 ? 180 : 120));
      M5Cardputer.Display.setBrightness(gFlags.brightness);
    }
    prefs::save();   // persist every change
  }
}

// ---------------------------------------------------------------------------
//  Manual UTC clock set (GPS sets it automatically when a Cap has a fix).
// ---------------------------------------------------------------------------
void setClock() {
  String s = ui::textInput("UTC YYYYMMDDhhmmss", "");
  if (s.length() < 14) { ui::toast("need 14 digits", 1000); return; }
  clk::setUTC(s.substring(0,4).toInt(), s.substring(4,6).toInt(), s.substring(6,8).toInt(),
              s.substring(8,10).toInt(), s.substring(10,12).toInt(), s.substring(12,14).toInt());
  ui::toast(clk::stamp().c_str(), 1500);
}

// ---------------------------------------------------------------------------
//  System info.
// ---------------------------------------------------------------------------
void sysInfo() {
  ui::header("System");
  auto& d = M5Cardputer.Display;
  uint8_t mac[6]; esp_wifi_get_mac(WIFI_IF_STA, mac);
  char m[18]; snprintf(m, sizeof(m), "%02X:%02X:%02X:%02X:%02X:%02X",
                       mac[0],mac[1],mac[2],mac[3],mac[4],mac[5]);
  d.setCursor(4, 20);  d.print("CardOps v" CARDOPS_VERSION);
#ifdef CARDOPS_BOARD_ADV
  d.setCursor(4, 34);  d.print("Board : Cardputer-Adv");
#else
  d.setCursor(4, 34);  d.print("Board : Cardputer v1.1");
#endif
  d.setCursor(4, 48);  d.print("MAC   : "); d.print(m);
  d.setCursor(4, 62);  d.print("Flash : "); d.print(ESP.getFlashChipSize() / (1024*1024)); d.print(" MB");
  d.setCursor(4, 76);  d.print("Heap  : "); d.print(ESP.getFreeHeap() / 1024); d.print(" KB");
  d.setCursor(4, 90);  d.print("SD    : "); d.print(sdlog::mounted() ? "mounted" : "none");
  int bat = M5.Power.getBatteryLevel();
  d.setCursor(4, 104); d.print("Batt  : ");
  if (bat < 0) d.print("n/a"); else { d.print(bat); d.print("% "); d.print(M5.Power.isCharging() ? "chg" : ""); }
  d.setCursor(4, 120); d.setTextColor(0x8410, 0x0000); d.print("` = back");
  while (ui::readKey() != KEY_BACK) delay(20);
}

}  // namespace mod
