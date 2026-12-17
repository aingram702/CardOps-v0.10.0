// =============================================================================
//  wifi_scan.cpp - passive AP enumeration (802.11 b/g/n, 2.4 GHz).
//  Fully passive. Sorts by signal, flags evil-twin candidates (same SSID, many
//  BSSIDs), per-AP detail view with optional OUI vendor lookup, GPS-tagged CSV.
// =============================================================================
#include "modules.h"
#include "../ui.h"
#include "../sdlog.h"
#include "../config.h"
#include "../gps.h"
#include <WiFi.h>
#include <SD.h>
#include <algorithm>

namespace mod {

static const char* encStr(wifi_auth_mode_t m) {
  switch (m) {
    case WIFI_AUTH_OPEN:            return "OPEN";
    case WIFI_AUTH_WEP:             return "WEP";
    case WIFI_AUTH_WPA_PSK:         return "WPA";
    case WIFI_AUTH_WPA2_PSK:        return "WPA2";
    case WIFI_AUTH_WPA_WPA2_PSK:    return "WPA/2";
    case WIFI_AUTH_WPA2_ENTERPRISE: return "WPA2-E";
    case WIFI_AUTH_WPA3_PSK:        return "WPA3";
    case WIFI_AUTH_WPA2_WPA3_PSK:   return "WPA2/3";
    default:                        return "?";
  }
}

// Optional OUI vendor lookup from /cardops/oui.txt ("AABBCC Vendor Name" lines).
static String ouiVendor(const String& bssid) {
  String pfx = bssid; pfx.replace(":", ""); pfx = pfx.substring(0, 6); pfx.toUpperCase();
  if (!sdlog::begin()) return "";
  File f = SD.open(LOG_ROOT "/oui.txt", FILE_READ);
  if (!f) return "";
  String vendor;
  while (f.available()) {
    String line = f.readStringUntil('\n'); line.trim();
    if (line.length() < 7) continue;
    String p = line.substring(0, 6); p.toUpperCase();
    if (p == pfx) { vendor = line.substring(6); vendor.trim(); break; }
  }
  f.close();
  return vendor;
}

void wifiScan() {
  ui::header("WiFi Scan");
  gps::begin();
  WiFi.mode(WIFI_STA);
  WiFi.disconnect(true, true);
  delay(100);

  ui::toast("Scanning 2.4GHz...", 300);
  int n = WiFi.scanNetworks(/*async*/false, /*hidden*/true);
  gps::update();
  if (n <= 0) { ui::toast("No APs found", 1200); return; }

  // sort indices by RSSI (strongest first)
  std::vector<int> idx(n);
  for (int i = 0; i < n; ++i) idx[i] = i;
  std::sort(idx.begin(), idx.end(), [](int a, int b){ return WiFi.RSSI(a) > WiFi.RSSI(b); });

  // evil-twin: count BSSIDs per (non-hidden) SSID
  auto twinCount = [&](int i) {
    if (WiFi.SSID(i).length() == 0) return 0;
    int c = 0;
    for (int j = 0; j < n; ++j)
      if (j != i && WiFi.SSID(j) == WiFi.SSID(i) && WiFi.BSSIDstr(j) != WiFi.BSSIDstr(i)) c++;
    return c;
  };

  // log to CSV (GPS-tagged)
  String path = sdlog::uniquePath("scan", "csv");
  sdlog::appendLine(path, "ssid,bssid,channel,rssi,enc,hidden,twins,lat,lon");

  std::vector<String> rows; rows.reserve(n);
  for (int r = 0; r < n; ++r) {
    int i = idx[r];
    String ssid = WiFi.SSID(i);
    bool hidden = ssid.length() == 0;
    int twins = twinCount(i);
    sdlog::appendLine(path, (hidden ? "<hidden>" : ssid) + "," + WiFi.BSSIDstr(i) + "," +
                            String(WiFi.channel(i)) + "," + String(WiFi.RSSI(i)) + "," +
                            encStr(WiFi.encryptionType(i)) + "," + (hidden ? "1" : "0") + "," +
                            String(twins) + "," + gps::csv());
    char row[52];
    snprintf(row, sizeof(row), "%s%4d c%-2d %-6s %s", twins ? "!" : " ",
             WiFi.RSSI(i), WiFi.channel(i), encStr(WiFi.encryptionType(i)),
             (hidden ? "<hidden>" : ssid.c_str()));
    rows.push_back(String(row));
  }

  String title = "APs:" + String(n) + (gps::hasFix() ? " +gps" : "");
  for (;;) {
    int sel = ui::menu(title.c_str(), rows);
    if (sel < 0) break;
    int i = idx[sel];
    // detail view
    ui::LogPane dp(WiFi.SSID(i).length() ? WiFi.SSID(i) : String("<hidden>"));
    dp.push("BSSID " + WiFi.BSSIDstr(i));
    dp.push("ch " + String(WiFi.channel(i)) + "  " + String(WiFi.RSSI(i)) + " dBm");
    dp.push("enc  " + String(encStr(WiFi.encryptionType(i))));
    String v = ouiVendor(WiFi.BSSIDstr(i));
    if (v.length()) dp.push("oui  " + v.substring(0, 30));
    int tw = twinCount(i);
    if (tw) dp.push("** EVIL-TWIN? " + String(tw + 1) + " BSSIDs **");
    dp.status("`=back");
    while (!dp.pumpExit()) delay(20);
  }
  WiFi.scanDelete();
}

}  // namespace mod
