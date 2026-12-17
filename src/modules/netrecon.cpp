// =============================================================================
//  netrecon.cpp - post-association network reconnaissance.
//    hostDiscovery  - ICMP ping sweep of the local /24
//    serviceBanners - grab banners on common ports of a host
//    dhcpRecon      - gateway / DNS / subnet / captive-portal detection
//    mdnsEnum       - mDNS + SSDP + NBNS service discovery
//  All require joining a target WLAN (operator supplies creds). These are
//  active on the network (full TCP handshakes, broadcast queries) and legitimate
//  only inside your engagement scope.
// =============================================================================
#include "modules.h"
#include "../ui.h"
#include "../sdlog.h"
#include "../config.h"
#include "../rtcclock.h"
#include "../session.h"
#include <WiFi.h>
#include <WiFiUdp.h>
#include <ESPmDNS.h>
#include "ping/ping_sock.h"
#include "lwip/ip_addr.h"

namespace mod {

// ---- join helper -----------------------------------------------------------
static bool ensureJoined() {
  if (WiFi.status() == WL_CONNECTED) return true;
  String ssid = ui::textInput("SSID");
  if (ssid.isEmpty()) return false;
  String pass = ui::textInput("Password", "", true);
  ui::header("Joining...");
  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid.c_str(), pass.length() ? pass.c_str() : nullptr);
  uint32_t t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < 12000) delay(200);
  if (WiFi.status() != WL_CONNECTED) { ui::toast("Join failed", 1200); return false; }
  return true;
}

// ---- ICMP ping (IDF lwip) --------------------------------------------------
static volatile bool s_pingReply = false, s_pingDone = false;
static void pingOk(esp_ping_handle_t, void*)  { s_pingReply = true; }
static void pingEnd(esp_ping_handle_t, void*) { s_pingDone = true; }

static bool pingHost(IPAddress ip, uint32_t toMs) {
  s_pingReply = false; s_pingDone = false;
  ip_addr_t target; IP_ADDR4(&target, ip[0], ip[1], ip[2], ip[3]);
  esp_ping_config_t cfg = ESP_PING_DEFAULT_CONFIG();
  cfg.target_addr = target; cfg.count = 1; cfg.timeout_ms = toMs; cfg.interval_ms = 10;
  esp_ping_callbacks_t cbs = {};
  cbs.on_ping_success = pingOk; cbs.on_ping_end = pingEnd; cbs.cb_args = nullptr;
  esp_ping_handle_t h;
  if (esp_ping_new_session(&cfg, &cbs, &h) != ESP_OK) return false;
  esp_ping_start(h);
  uint32_t t0 = millis();
  while (!s_pingDone && millis() - t0 < toMs + 400) delay(5);
  esp_ping_stop(h); esp_ping_delete_session(h);
  return s_pingReply;
}

void hostDiscovery() {
  if (!ensureJoined()) return;
  IPAddress me = WiFi.localIP();
  String path = sdlog::uniquePath("hosts", "csv");
  sdlog::appendLine(path, "time,ip,up");
  ui::LogPane pane("Host discovery");
  pane.push("sweeping " + String(me[0]) + "." + me[1] + "." + me[2] + ".0/24");
  int up = 0;
  for (int host = 1; host <= 254; ++host) {
    if (pane.pumpExit()) break;
    IPAddress ip(me[0], me[1], me[2], host);
    if (pingHost(ip, 120)) {
      up++;
      sdlog::appendLine(path, clk::stamp() + "," + ip.toString() + ",1");
      session::bump("hosts_up");
      pane.push(ip.toString());
    }
    pane.status(String(host) + "/254 up:" + String(up) + "  `=back");
  }
  pane.push("done: " + String(up) + " up");
  while (!pane.pumpExit()) delay(20);
}

// ---- banner grab -----------------------------------------------------------
static const uint16_t kBannerPorts[] = { 21,22,23,25,80,110,143,443,3306,5900,8080 };
static const int kBannerN = sizeof(kBannerPorts) / sizeof(kBannerPorts[0]);

static String sanitize(const String& s) {
  String o;
  for (size_t i = 0; i < s.length() && o.length() < 80; ++i) {
    char c = s[i];
    o += (c >= 32 && c < 127) ? c : '.';
  }
  return o;
}

void serviceBanners() {
  if (!ensureJoined()) return;
  IPAddress gw = WiFi.gatewayIP();
  String def = gw.toString();
  String s = ui::textInput("Target IP", def);
  IPAddress tgt;
  if (s.isEmpty() || !tgt.fromString(s)) return;

  String path = sdlog::uniquePath("banners", "csv");
  sdlog::appendLine(path, "time,ip,port,banner");
  ui::LogPane pane("Banners " + tgt.toString());
  for (int i = 0; i < kBannerN; ++i) {
    if (pane.pumpExit()) break;
    uint16_t port = kBannerPorts[i];
    WiFiClient c; c.setTimeout(1);
    if (!c.connect(tgt, port, 400)) { pane.status(String(i + 1) + "/" + kBannerN); continue; }
    if (port == 80 || port == 8080 || port == 443)
      c.print("HEAD / HTTP/1.0\r\nHost: " + tgt.toString() + "\r\n\r\n");
    uint32_t t0 = millis(); String banner;
    while (millis() - t0 < 700 && banner.length() < 120) {
      while (c.available()) banner += (char)c.read();
      delay(10);
    }
    c.stop();
    banner = sanitize(banner);
    sdlog::appendLine(path, clk::stamp() + "," + tgt.toString() + "," + port + ",\"" + banner + "\"");
    session::bump("banners");
    pane.push(String(port) + " " + (banner.length() ? banner.substring(0, 24) : "(open)"));
    pane.status(String(i + 1) + "/" + kBannerN + "  `=back");
  }
  while (!pane.pumpExit()) delay(20);
}

// ---- DHCP / gateway recon --------------------------------------------------
void dhcpRecon() {
  if (!ensureJoined()) return;
  String path = sdlog::uniquePath("netinfo", "csv");
  sdlog::appendLine(path, "key,value");
  auto rec = [&](const char* k, const String& v){ sdlog::appendLine(path, String(k) + "," + v); };
  rec("ip", WiFi.localIP().toString());
  rec("subnet", WiFi.subnetMask().toString());
  rec("gateway", WiFi.gatewayIP().toString());
  rec("dns", WiFi.dnsIP().toString());
  rec("mac", WiFi.macAddress());
  rec("rssi", String(WiFi.RSSI()));
  rec("ssid", WiFi.SSID());

  // captive-portal probe: expect HTTP 204, otherwise likely intercepted
  String captive = "unknown";
  WiFiClient c; c.setTimeout(2);
  if (c.connect("connectivitycheck.gstatic.com", 80, 2500)) {
    c.print("GET /generate_204 HTTP/1.0\r\nHost: connectivitycheck.gstatic.com\r\n\r\n");
    uint32_t t0 = millis(); String resp;
    while (millis() - t0 < 2500 && resp.length() < 64) { while (c.available()) resp += (char)c.read(); delay(10); }
    c.stop();
    captive = resp.indexOf("204") >= 0 ? "open" : "intercepted?";
  }
  rec("captive", captive);

  ui::LogPane pane("Net info");
  pane.push("ip " + WiFi.localIP().toString());
  pane.push("gw " + WiFi.gatewayIP().toString());
  pane.push("dns " + WiFi.dnsIP().toString());
  pane.push("mask " + WiFi.subnetMask().toString());
  pane.push("captive: " + captive);
  session::bump("netinfo");
  pane.status("saved netinfo.csv  `=back");
  while (!pane.pumpExit()) delay(20);
}

// ---- mDNS + SSDP + NBNS ----------------------------------------------------
static void doMdns(const String& path, ui::LogPane& pane) {
  const char* svcs[][2] = {
    {"http","tcp"},{"https","tcp"},{"ssh","tcp"},{"smb","tcp"},{"printer","tcp"},
    {"ipp","tcp"},{"raop","tcp"},{"googlecast","tcp"},{"workstation","tcp"},{"airplay","tcp"} };
  MDNS.begin("cardops");
  for (auto& s : svcs) {
    int n = MDNS.queryService(s[0], s[1]);
    for (int i = 0; i < n; ++i) {
      String line = String("mdns,") + s[0] + "," + MDNS.hostname(i) + "," +
                    MDNS.IP(i).toString() + ":" + MDNS.port(i);
      sdlog::appendLine(path, clk::stamp() + "," + line);
      session::bump("mdns");
      pane.push("mDNS " + MDNS.hostname(i).substring(0, 18));
    }
  }
  MDNS.end();
}

static void doSsdp(const String& path, ui::LogPane& pane) {
  WiFiUDP udp; udp.begin(0);
  const char* m = "M-SEARCH * HTTP/1.1\r\nHOST: 239.255.255.250:1900\r\n"
                  "MAN: \"ssdp:discover\"\r\nMX: 2\r\nST: ssdp:all\r\n\r\n";
  udp.beginPacket(IPAddress(239,255,255,250), 1900);
  udp.write((const uint8_t*)m, strlen(m));
  udp.endPacket();
  uint32_t t0 = millis();
  while (millis() - t0 < 2500) {
    int sz = udp.parsePacket();
    if (sz > 0) {
      char buf[600]; int n = udp.read(buf, min(sz, 599)); buf[n < 0 ? 0 : n] = 0;
      String resp(buf), server;
      int si = resp.indexOf("SERVER:");
      if (si < 0) si = resp.indexOf("Server:");
      if (si >= 0) { int e = resp.indexOf('\r', si); server = resp.substring(si + 7, e < 0 ? resp.length() : e); server.trim(); }
      sdlog::appendLine(path, clk::stamp() + ",ssdp," + udp.remoteIP().toString() + ",\"" + sanitize(server) + "\"");
      session::bump("ssdp");
      pane.push("SSDP " + udp.remoteIP().toString());
    }
    if (pane.pumpExit()) break;
    delay(5);
  }
  udp.stop();
}

static void doNbns(const String& path, ui::LogPane& pane) {
  // NBSTAT node-status wildcard query to the /24 broadcast.
  uint8_t q[50] = {
    0x13,0x37, 0x00,0x00, 0x00,0x01, 0x00,0x00, 0x00,0x00, 0x00,0x00,
    0x20, 'C','K','A','A','A','A','A','A','A','A','A','A','A','A','A','A',
    'A','A','A','A','A','A','A','A','A','A','A','A','A','A', 0x00,
    0x00,0x21, 0x00,0x01 };
  IPAddress me = WiFi.localIP();
  IPAddress bc(me[0], me[1], me[2], 255);
  WiFiUDP udp; udp.begin(0);
  udp.beginPacket(bc, 137); udp.write(q, sizeof(q)); udp.endPacket();
  uint32_t t0 = millis();
  while (millis() - t0 < 2000) {
    int sz = udp.parsePacket();
    if (sz > 56) {
      uint8_t buf[300]; int n = udp.read(buf, min(sz, 299));
      // name table starts after the 12-byte header, echoed question (34),
      // answer RR name(34)+type(2)+class(2)+ttl(4)+rdlen(2); num_names at ~offset 56
      String name;
      if (n > 57) {
        int off = 57;                 // first name entry
        for (int i = 0; i < 15 && off + i < n; ++i) {
          char c = buf[off + i];
          if (c >= 32 && c < 127) name += c;
        }
        name.trim();
      }
      sdlog::appendLine(path, clk::stamp() + ",nbns," + udp.remoteIP().toString() + ",\"" + sanitize(name) + "\"");
      session::bump("nbns");
      pane.push("NBNS " + udp.remoteIP().toString() + " " + name);
    }
    if (pane.pumpExit()) break;
    delay(5);
  }
  udp.stop();
}

void mdnsEnum() {
  if (!ensureJoined()) return;
  String path = sdlog::uniquePath("discovery", "csv");
  sdlog::appendLine(path, "time,proto,detail,addr");
  ui::LogPane pane("mDNS/SSDP/NBNS");
  pane.push("querying...");
  doMdns(path, pane);
  doSsdp(path, pane);
  doNbns(path, pane);
  pane.push("done -> discovery.csv");
  while (!pane.pumpExit()) delay(20);
}

}  // namespace mod
