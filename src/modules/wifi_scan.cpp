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
#include "../session.h"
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
  String path = sdlog::beginCsv("scan", "wifi_scan",
                                "ssid,bssid,channel,rssi,enc,hidden,twins,lat,lon");
  String jpath = sdlog::jsonSibling(path);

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
    if (gFlags.jsonExport)
      sdlog::appendLine(jpath, "{\"ssid\":\"" + sdlog::jesc(hidden ? "<hidden>" : ssid) +
        "\",\"bssid\":\"" + WiFi.BSSIDstr(i) + "\",\"ch\":" + WiFi.channel(i) +
        ",\"rssi\":" + WiFi.RSSI(i) + ",\"enc\":\"" + encStr(WiFi.encryptionType(i)) +
        "\",\"hidden\":" + (hidden ? "true" : "false") + ",\"twins\":" + twins +
        ",\"gps\":\"" + gps::csv() + "\"}");
    char row[52];
    snprintf(row, sizeof(row), "%s%4d c%-2d %-6s %s", twins ? "!" : " ",
             WiFi.RSSI(i), WiFi.channel(i), encStr(WiFi.encryptionType(i)),
             (hidden ? "<hidden>" : ssid.c_str()));
    rows.push_back(String(row));
  }

  session::bump("wifi_aps", n);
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
    dp.status("t=set target  `=back");
    for (;;) {
      char k = ui::readKey();
      if (k == KEY_BACK) break;
      if (k == 't') {
        gTarget.set = true;
        memcpy(gTarget.bssid, WiFi.BSSID(i), 6);
        strncpy(gTarget.ssid, WiFi.SSID(i).c_str(), 32); gTarget.ssid[32] = 0;
        gTarget.channel = WiFi.channel(i);
        gTarget.haveClient = false;
        ui::toast("target set", 800);
        break;
      }
      delay(10);
    }
  }
  WiFi.scanDelete();
}

}  // namespace mod
