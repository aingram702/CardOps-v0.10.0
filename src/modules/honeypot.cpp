// =============================================================================
//  honeypot.cpp - open "honeypot" AP that logs who associates (no credential
//  capture, no portal). A low-false-positive tripwire: on your own network,
//  anything that connects to a lure SSID is worth investigating.
// =============================================================================
#include "modules.h"
#include "../ui.h"
#include "../sdlog.h"
#include "../config.h"
#include "../rtcclock.h"
#include "../session.h"
#include <WiFi.h>
#include <esp_wifi.h>

namespace mod {

static String mac6(const uint8_t* m) {
  char b[18];
  snprintf(b, sizeof(b), "%02X:%02X:%02X:%02X:%02X:%02X", m[0],m[1],m[2],m[3],m[4],m[5]);
  return String(b);
}

void honeypot() {
  std::vector<String> ssids = { "Free_WiFi", "Guest", "corp-guest", "setup", "default" };
  int si = ui::menu("Honeypot SSID", ssids);
  if (si < 0) return;

  WiFi.mode(WIFI_AP);
  WiFi.softAP(ssids[si].c_str());   // open lure
  String path = sdlog::beginCsv("honeypot", "honeypot", "time,mac");

  // track seen MACs so we only log new associations
  std::vector<String> seen;
  ui::LogPane pane("Honeypot: " + ssids[si]);
  pane.push("logging associations...");
  uint32_t lastStat = 0;
  for (;;) {
    if (pane.pumpExit()) break;
    wifi_sta_list_t stations;
    if (esp_wifi_ap_get_sta_list(&stations) == ESP_OK) {
      for (int i = 0; i < stations.num; ++i) {
        String m = mac6(stations.sta[i].mac);
        bool known = false;
        for (auto& s : seen) if (s == m) { known = true; break; }
        if (!known) {
          seen.push_back(m);
          sdlog::appendLine(path, clk::stamp() + "," + m);
          session::bump("honeypot_hits");
          pane.push("JOIN " + m);
        }
      }
    }
    if (millis() - lastStat > 500) {
      pane.status("clients:" + String(WiFi.softAPgetStationNum()) +
                  " seen:" + String((int)seen.size()) + "  `=back");
      lastStat = millis();
    }
    delay(50);
  }
  WiFi.softAPdisconnect(true);
  ui::toast("honeypot.csv saved", 900);
}

}  // namespace mod
