// =============================================================================
//  portalclone.cpp - scrape a real web/portal page to SD for higher-fidelity
//  captive-portal pretexts. Fetches a URL and saves it as a portal page; the
//  captive-portal module then lists it. You still must add a form that POSTs
//  fields `u`/`p` to /login for capture (the raw clone usually won't).
//  Fetching is passive recon; serving it (the portal) stays gated.
// =============================================================================
#include "modules.h"
#include "../ui.h"
#include "../sdlog.h"
#include "../config.h"
#include "../netid.h"
#include <WiFi.h>
#include <HTTPClient.h>
#include <SD.h>

namespace mod {

static bool joinIfNeeded() {
  if (WiFi.status() == WL_CONNECTED) return true;
  String ssid = ui::textInput("Join SSID (for fetch)");
  if (ssid.isEmpty()) return false;
  String pass = ui::textInput("Password", "", true);
  WiFi.mode(WIFI_STA);
  WiFi.setHostname(netid::hostname());
  WiFi.begin(ssid.c_str(), pass.length() ? pass.c_str() : nullptr);
  uint32_t t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < 12000) delay(200);
  return WiFi.status() == WL_CONNECTED;
}

void portalClone() {
  if (!joinIfNeeded()) { ui::toast("not connected", 1000); return; }
  String url = ui::textInput("URL (http[s]://...)", "http://");
  if (url.length() < 8) return;
  if (!sdlog::begin()) { ui::toast("no SD (FAT32? System>remount)", 1600); return; }
  if (!SD.exists(LOG_ROOT "/portal")) SD.mkdir(LOG_ROOT "/portal");

  ui::LogPane pane("Portal clone");
  pane.push("fetching...");
  HTTPClient http;
  WiFiClient client;
  http.begin(client, url);
  http.addHeader("User-Agent", netid::userAgent());
  int code = http.GET();
  if (code <= 0) { pane.push("GET failed " + String(code)); while (!pane.pumpExit()) delay(20); http.end(); return; }

  File f = SD.open(LOG_ROOT "/portal/cloned.html", FILE_WRITE);
  if (!f) { pane.push("SD write failed"); http.end(); while (!pane.pumpExit()) delay(20); return; }
  WiFiClient* stream = http.getStreamPtr();
  int total = http.getSize(), got = 0;
  uint8_t buf[512];
  while (http.connected() && (total < 0 || got < total)) {
    size_t avail = stream->available();
    if (avail) {
      int n = stream->readBytes(buf, avail > sizeof(buf) ? sizeof(buf) : avail);
      f.write(buf, n); got += n;
      if (got > 400000) break;   // cap at ~400 KB
    } else delay(5);
    if ((total < 0) && !stream->available() && !http.connected()) break;
  }
  f.close(); http.end();

  pane.push("HTTP " + String(code) + "  " + String(got) + "B");
  pane.push("-> portal/cloned.html");
  pane.push("add u/p fields + /login");
  pane.status("`=back");
  while (!pane.pumpExit()) delay(20);
}

}  // namespace mod
