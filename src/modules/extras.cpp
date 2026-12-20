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
#include "../netid.h"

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
    if (gCaptureDeadline && (int32_t)(millis() - gCaptureDeadline) >= 0) break;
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
    String rem;
    if (gCaptureDeadline) {
      uint32_t r = gCaptureDeadline > millis() ? (gCaptureDeadline - millis()) / 1000 : 0;
      rem = " t-" + String(r) + "s";
    }
    pane.status((gps::hasFix() ? "FIX " + String(gps::sats()) + "sat " : "no-gps ") +
                "aps:" + String(seen) + rem + "  `=back");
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
      String("Theme: ")              + (gFlags.theme ? "stealth" : "bench"),
      "Back" };
    int s = ui::menu("Settings / RoE", items);
    if (s < 0 || s == 5) return;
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
      // cycle 60 -> 120 -> 180 -> 255 -> 60 (bench brightness)
      uint8_t b = gFlags.brightness;
      gFlags.brightness = (b >= 255) ? 60 : (b >= 180 ? 255 : (b >= 120 ? 180 : 120));
      ui::applyTheme();   // re-apply so stealth stays dim; bench uses the new value
    } else if (s == 4) {
      gFlags.theme = gFlags.theme ? 0 : 1;
      ui::applyTheme();
      netid::refresh();   // swap network identity with the theme
    }
    prefs::save();   // persist every change
  }
}

// ---------------------------------------------------------------------------
//  Manual UTC clock set (GPS sets it automatically when a Cap has a fix).
// ---------------------------------------------------------------------------
void setClock() {
  int c = ui::menu("Set clock", { "NTP (needs WiFi join)", "Manual UTC entry", "Back" });
  if (c < 0 || c == 2) return;
  if (c == 0) {
    if (WiFi.status() != WL_CONNECTED) { ui::toast("join a WLAN first", 1200); return; }
    ui::toast("NTP sync...", 300);
    ui::toast(clk::syncNtp() ? clk::stamp().c_str() : "NTP failed", 1500);
    return;
  }
  String s = ui::textInput("UTC YYYYMMDDhhmmss", "");
  if (s.length() < 14) { ui::toast("need 14 digits", 1000); return; }
  clk::setUTC(s.substring(0,4).toInt(), s.substring(4,6).toInt(), s.substring(6,8).toInt(),
              s.substring(8,10).toInt(), s.substring(10,12).toInt(), s.substring(12,14).toInt());
  ui::toast(clk::stamp().c_str(), 1500);
}

// ---------------------------------------------------------------------------
//  Timed / unattended capture: run a passive collector for a fixed duration,
//  then stop and flush the session summary. All three choices transmit nothing,
//  so a drop-box run stays within a passive RoE. gCaptureDeadline is honored by
//  the capture loops; it is always cleared on return.
// ---------------------------------------------------------------------------
void timedCapture() {
  int s = ui::menu("Timed capture", { "Probe recon", "Packet capture", "Wardrive", "Back" });
  if (s < 0 || s == 3) return;
  int d = ui::menu("Duration", { "1 min", "5 min", "15 min", "30 min", "60 min", "Back" });
  if (d < 0 || d == 5) return;
  const uint32_t mins[] = { 1, 5, 15, 30, 60 };
  gCaptureDeadline = millis() + mins[d] * 60000UL;
  ui::toast(("running " + String(mins[d]) + " min").c_str(), 900);
  if      (s == 0) wifiRecon();
  else if (s == 1) pktMon();
  else             wardrive();
  gCaptureDeadline = 0;              // always clear, even on early Back
  ui::toast("timed capture done", 1200);
}

// ---------------------------------------------------------------------------
//  Stealth / drop-box: run a capture with the screen dark. A keypress still
//  reaches the running module to exit; brightness is restored on return.
// ---------------------------------------------------------------------------
void stealthMode() {
  int s = ui::menu("Stealth capture", { "Probe recon", "Packet capture", "WIDS deauth", "Back" });
  if (s < 0 || s == 3) return;
  if (!ui::confirm("Stealth mode", "screen goes dark", "`=exit the capture")) return;
  uint8_t b = gFlags.brightness;
  M5Cardputer.Display.setBrightness(0);
  if (s == 0) wifiRecon();
  else if (s == 1) pktMon();
  else if (s == 2) wids();
  M5Cardputer.Display.setBrightness(b);
}

// ---------------------------------------------------------------------------
//  System info.
// ---------------------------------------------------------------------------
void sysInfo() {
  auto& d = M5Cardputer.Display;
  for (;;) {
    ui::header("System");
    d.setCursor(4, 20);  d.print("CardOps v" CARDOPS_VERSION);
#ifdef CARDOPS_BOARD_ADV
    d.setCursor(4, 34);  d.print("Board : Cardputer-Adv");
#else
    d.setCursor(4, 34);  d.print("Board : Cardputer v1.1");
#endif
    d.setCursor(4, 48);  d.print("MAC   : "); d.print(netid::macStr(0));
    d.setCursor(4, 62);  d.print("Prof  : "); d.print(netid::stealth() ? "Samsung (stealth)" : "real");
    d.setCursor(4, 76);  d.print("SD    : "); d.print(sdlog::mounted() ? sdlog::cardInfo() : String("none"));
    d.setCursor(4, 90);  d.print("Heap  : "); d.print(ESP.getFreeHeap() / 1024); d.print(" KB");
    int bat = M5.Power.getBatteryLevel();
    d.setCursor(4, 104); d.print("Batt  : ");
    if (bat < 0) d.print("n/a"); else { d.print(bat); d.print("% "); d.print(M5.Power.isCharging() ? "chg" : ""); }
    d.setCursor(4, 120); d.setTextColor(0x8410, 0x0000);
    d.print("r=remount SD  b=theme  ` = back");
    for (;;) {
      int k = ui::readKey();
      if (k == KEY_BACK) return;
      if (k == 'r') { ui::toast(sdlog::remount() ? sdlog::cardInfo().c_str()
                                                 : "no SD (FAT32?)", 1400); break; }
      if (k == 'b') { ui::cycleTheme(); prefs::save(); break; }  // redraw in new theme
      delay(20);
    }
  }
}

}  // namespace mod
