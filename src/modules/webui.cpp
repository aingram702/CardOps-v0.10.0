// =============================================================================
//  webui.cpp - SoftAP admin web UI: browse & download loot and edit cardops.ini
//  from a phone/laptop without pulling the SD card. The AP is WPA2 with a
//  shown password (not open) so loot isn't broadcast in the clear.
// =============================================================================
#include "modules.h"
#include "../ui.h"
#include "../sdlog.h"
#include "../config.h"
#include <WiFi.h>
#include <WebServer.h>
#include <SD.h>

namespace mod {

static WebServer s_web(80);

static void handleRoot() {
  String html = "<!doctype html><html><head><meta name=viewport "
                "content='width=device-width,initial-scale=1'><title>CardOps</title>"
                "<style>body{font-family:sans-serif;margin:16px}a{display:block;padding:6px 0}"
                "textarea{width:100%;height:160px}</style></head><body><h2>CardOps loot</h2>";
  File dir = SD.open(LOG_ROOT);
  if (dir) {
    for (File e = dir.openNextFile(); e; e = dir.openNextFile()) {
      if (!e.isDirectory()) {
        String n = e.name(); n = n.substring(n.lastIndexOf('/') + 1);
        html += "<a href='/dl?f=" + n + "'>" + n + "  (" + String((uint32_t)e.size()) + " B)</a>";
      }
      e.close();
    }
    dir.close();
  }
  // config editor
  String ini;
  File cf = SD.open(LOG_ROOT "/cardops.ini", FILE_READ);
  if (cf) { while (cf.available()) ini += (char)cf.read(); cf.close(); }
  html += "<h3>cardops.ini</h3><form method=POST action=/cfg>"
          "<textarea name=ini>" + ini + "</textarea><br><button>Save</button></form>";
  html += "</body></html>";
  s_web.send(200, "text/html", html);
}

static void handleDl() {
  String f = s_web.arg("f");
  if (f.indexOf("..") >= 0 || f.indexOf('/') >= 0) { s_web.send(400, "text/plain", "bad name"); return; }
  String path = String(LOG_ROOT) + "/" + f;
  File file = SD.open(path, FILE_READ);
  if (!file) { s_web.send(404, "text/plain", "not found"); return; }
  s_web.streamFile(file, "application/octet-stream");
  file.close();
}

static void handleCfg() {
  String ini = s_web.arg("ini");
  File f = SD.open(LOG_ROOT "/cardops.ini", FILE_WRITE);
  if (f) { f.print(ini); f.close(); }
  s_web.sendHeader("Location", "/", true);
  s_web.send(303, "text/plain", "saved");
}

void webUi() {
  if (!sdlog::begin()) { ui::toast("no SD", 1000); return; }
  // AP password derived from MAC so it's stable per-device but not open.
  uint8_t mac[6]; WiFi.macAddress(mac);
  char pw[16]; snprintf(pw, sizeof(pw), "cardops%02X%02X", mac[4], mac[5]);
  WiFi.mode(WIFI_AP);
  WiFi.softAP("CardOps-Admin", pw);
  IPAddress ip = WiFi.softAPIP();

  s_web.on("/", handleRoot);
  s_web.on("/dl", handleDl);
  s_web.on("/cfg", HTTP_POST, handleCfg);
  s_web.begin();

  ui::LogPane pane("Web UI (admin AP)");
  pane.push("SSID CardOps-Admin");
  pane.push("pass " + String(pw));
  pane.push("http://" + ip.toString());
  for (;;) {
    if (pane.pumpExit()) break;
    s_web.handleClient();
    pane.status("clients:" + String(WiFi.softAPgetStationNum()) + "  `=back");
    delay(2);
  }
  s_web.stop();
  WiFi.softAPdisconnect(true);
  ui::toast("web UI stopped", 900);
}

}  // namespace mod
