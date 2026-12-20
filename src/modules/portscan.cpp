// =============================================================================
//  portscan.cpp - TCP connect scan of a single host on the joined network.
//  Joins a WLAN (operator supplies creds), then runs a non-SYN-stealth connect
//  scan across a common-ports list + optional custom range. Connect scans are
//  the quietest an ESP32 can do (full TCP handshake, logged by the target).
// =============================================================================
#include "modules.h"
#include "../ui.h"
#include "../sdlog.h"
#include "../config.h"
#include "../rtcclock.h"
#include "../netid.h"
#include <WiFi.h>

namespace mod {

static const uint16_t kCommon[] = {
  21,22,23,25,53,80,110,135,139,143,161,389,443,445,465,587,631,
  993,995,1433,1521,2049,3306,3389,5432,5900,6379,8000,8080,8443,9100,27017 };
static const int kCommonN = sizeof(kCommon) / sizeof(kCommon[0]);

static bool probe(IPAddress ip, uint16_t port, uint16_t toMs) {
  WiFiClient c;
  c.setTimeout(toMs);
  bool open = c.connect(ip, port, toMs);
  if (open) c.stop();
  return open;
}

void portScan() {
  // 1) join target WLAN if not already connected
  if (WiFi.status() != WL_CONNECTED) {
    String ssid = ui::textInput("SSID");
    if (ssid.isEmpty()) return;
    String pass = ui::textInput("Password", "", true);
    ui::header("Joining...");
    WiFi.mode(WIFI_STA);
    WiFi.setHostname(netid::hostname());
    WiFi.begin(ssid.c_str(), pass.length() ? pass.c_str() : nullptr);
    uint32_t t0 = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - t0 < 12000) delay(200);
    if (WiFi.status() != WL_CONNECTED) { ui::toast("Join failed", 1200); return; }
  }
  if (!clk::isSet()) clk::syncNtp();   // opportunistic time sync while associated

  IPAddress gw = WiFi.gatewayIP();
  IPAddress me = WiFi.localIP();

  // 2) choose target: gateway, self /24 host, or typed IP
  std::vector<String> opt = {
    "Gateway " + gw.toString(),
    "Enter IP...",
    "My IP " + me.toString() };
  int o = ui::menu("Scan target", opt);
  if (o < 0) return;
  IPAddress target = gw;
  if (o == 1) {
    String s = ui::textInput("Target IP", me.toString());
    if (s.isEmpty() || !target.fromString(s)) return;
  } else if (o == 2) target = me;

  String path = sdlog::beginCsv("portscan", "portscan", "target,port,state");

  ui::LogPane pane("Port scan");
  pane.push("tgt " + target.toString());
  int openN = 0;
  uint32_t t0 = millis();
  for (int i = 0; i < kCommonN; ++i) {
    if (pane.pumpExit()) break;
    uint16_t p = kCommon[i];
    bool open = probe(target, p, 350);
    if (open) {
      openN++;
      sdlog::appendLine(path, target.toString() + "," + p + ",open");
      pane.push(String(p) + "  OPEN");
    }
    pane.progress(i + 1, kCommonN, t0, "open:" + String(openN));
  }
  pane.push("done: " + String(openN) + " open");
  // hold until Back
  while (!pane.pumpExit()) delay(20);
}

}  // namespace mod
