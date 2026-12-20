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
#include "../netid.h"
#include <WiFi.h>
#include <WiFiUdp.h>
#include <ESPmDNS.h>
#include "ping/ping_sock.h"
#include "lwip/ip_addr.h"
#include "lwip/etharp.h"
#include "lwip/netif.h"

namespace mod {

// ---- join helper -----------------------------------------------------------
static bool ensureJoined() {
  if (WiFi.status() == WL_CONNECTED) return true;
  String ssid = ui::textInput("SSID");
  if (ssid.isEmpty()) return false;
  String pass = ui::textInput("Password", "", true);
  ui::header("Joining...");
  WiFi.mode(WIFI_STA);
  WiFi.setHostname(netid::hostname());   // DHCP hostname matches the active profile
  WiFi.begin(ssid.c_str(), pass.length() ? pass.c_str() : nullptr);
  uint32_t t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < 12000) delay(200);
  if (WiFi.status() != WL_CONNECTED) { ui::toast("Join failed", 1200); return false; }
  if (!clk::isSet()) clk::syncNtp();   // opportunistic time sync while associated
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
  String path = sdlog::beginCsv("hosts", "host_sweep", "time,ip,up");
  ui::LogPane pane("Host discovery");
  pane.push("sweeping " + String(me[0]) + "." + me[1] + "." + me[2] + ".0/24");
  int up = 0;
  uint32_t t0 = millis();
  for (int host = 1; host <= 254; ++host) {
    if (pane.pumpExit()) break;
    IPAddress ip(me[0], me[1], me[2], host);
    if (pingHost(ip, 120)) {
      up++;
      sdlog::appendLine(path, clk::stamp() + "," + ip.toString() + ",1");
      session::bump("hosts_up");
      pane.push(ip.toString());
    }
    pane.progress(host, 254, t0, "up:" + String(up));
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

  String path = sdlog::beginCsv("banners", "banners", "time,ip,port,banner");
  ui::LogPane pane("Banners " + tgt.toString());
  uint32_t t0 = millis();
  for (int i = 0; i < kBannerN; ++i) {
    if (pane.pumpExit()) break;
    uint16_t port = kBannerPorts[i];
    WiFiClient c; c.setTimeout(1);
    if (!c.connect(tgt, port, 400)) { pane.progress(i + 1, kBannerN, t0); continue; }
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
    pane.progress(i + 1, kBannerN, t0);
  }
  while (!pane.pumpExit()) delay(20);
}

// ---- DHCP / gateway recon --------------------------------------------------
void dhcpRecon() {
  if (!ensureJoined()) return;
  String path = sdlog::beginCsv("netinfo", "netinfo", "key,value");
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
  String path = sdlog::beginCsv("discovery", "discovery", "time,proto,detail,addr");
  ui::LogPane pane("mDNS/SSDP/NBNS");
  pane.push("querying...");
  doMdns(path, pane);
  doSsdp(path, pane);
  doNbns(path, pane);
  pane.push("done -> discovery.csv");
  while (!pane.pumpExit()) delay(20);
}

// ---- ARP sweep -------------------------------------------------------------
void arpScan() {
  if (!ensureJoined()) return;
  struct netif* nif = netif_default;
  if (!nif) { ui::toast("no netif", 1000); return; }
  IPAddress me = WiFi.localIP();
  String path = sdlog::beginCsv("arp", "arp", "time,ip,mac");
  ui::LogPane pane("ARP scan");
  int found = 0;
  uint32_t t0 = millis();
  for (int host = 1; host <= 254; ++host) {
    if (pane.pumpExit()) break;
    ip4_addr_t ip; IP4_ADDR(&ip, me[0], me[1], me[2], host);
    etharp_request(nif, &ip);
    delay(25);
    struct eth_addr* eth = nullptr; const ip4_addr_t* ipret = nullptr;
    if (etharp_find_addr(nif, &ip, &eth, &ipret) >= 0 && eth) {
      char mac[18];
      snprintf(mac, sizeof(mac), "%02X:%02X:%02X:%02X:%02X:%02X",
               eth->addr[0],eth->addr[1],eth->addr[2],eth->addr[3],eth->addr[4],eth->addr[5]);
      IPAddress ipa(me[0], me[1], me[2], host);
      sdlog::appendLine(path, clk::stamp() + "," + ipa.toString() + "," + mac);
      session::bump("arp_hosts"); found++;
      pane.push(ipa.toString() + " " + mac);
    }
    pane.progress(host, 254, t0, "found:" + String(found));
  }
  pane.push("done: " + String(found));
  while (!pane.pumpExit()) delay(20);
}

// ---- HTTP fingerprint sweep -----------------------------------------------
void httpFinger() {
  if (!ensureJoined()) return;
  IPAddress me = WiFi.localIP();
  String path = sdlog::beginCsv("httpfp", "http_fp", "time,ip,status,server,title");
  ui::LogPane pane("HTTP fingerprint");
  int found = 0;
  uint32_t t0 = millis();
  for (int host = 1; host <= 254; ++host) {
    if (pane.pumpExit()) break;
    IPAddress ip(me[0], me[1], me[2], host);
    WiFiClient c; c.setTimeout(1);
    if (!c.connect(ip, 80, 250)) { pane.progress(host, 254, t0, "web:" + String(found)); continue; }
    c.print("GET / HTTP/1.0\r\nHost: " + ip.toString() + "\r\nUser-Agent: " + netid::userAgent() + "\r\n\r\n");
    uint32_t t0 = millis(); String resp;
    while (millis() - t0 < 1200 && resp.length() < 2048) { while (c.available()) resp += (char)c.read(); delay(5); }
    c.stop();
    if (resp.isEmpty()) continue;
    String status = resp.substring(0, max(0, (int)resp.indexOf('\r')));
    String server; int si = resp.indexOf("Server:"); if (si < 0) si = resp.indexOf("server:");
    if (si >= 0) { int e = resp.indexOf('\r', si); server = resp.substring(si + 7, e < 0 ? resp.length() : e); server.trim(); }
    String title; int ti = resp.indexOf("<title>"); if (ti < 0) ti = resp.indexOf("<TITLE>");
    if (ti >= 0) { int e = resp.indexOf('<', ti + 7); title = resp.substring(ti + 7, e < 0 ? resp.length() : e); title.trim(); }
    sdlog::appendLine(path, clk::stamp() + "," + ip.toString() + ",\"" + sanitize(status) + "\",\"" +
                            sanitize(server) + "\",\"" + sanitize(title) + "\"");
    session::bump("http_hosts"); found++;
    pane.push(ip.toString() + " " + title.substring(0, 20));
    pane.progress(host, 254, t0, "web:" + String(found));
  }
  while (!pane.pumpExit()) delay(20);
}

// ---- SNMP community check (v1 GET sysDescr.0) ------------------------------
static int snmpBuild(uint8_t* out, const String& comm) {
  const uint8_t oid[] = {0x2B,0x06,0x01,0x02,0x01,0x01,0x01,0x00}; int oidL = 8;
  uint8_t vb[32]; int v = 0;
  vb[v++] = 0x06; vb[v++] = oidL; memcpy(vb + v, oid, oidL); v += oidL; vb[v++] = 0x05; vb[v++] = 0x00;
  uint8_t vbw[48]; int w = 0; vbw[w++] = 0x30; vbw[w++] = v; memcpy(vbw + w, vb, v); w += v;
  uint8_t vbl[64]; int L = 0; vbl[L++] = 0x30; vbl[L++] = w; memcpy(vbl + L, vbw, w); L += w;
  uint8_t pdu[96]; int p = 0;
  pdu[p++]=0x02;pdu[p++]=0x04;pdu[p++]=0x12;pdu[p++]=0x34;pdu[p++]=0x56;pdu[p++]=0x78;
  pdu[p++]=0x02;pdu[p++]=0x01;pdu[p++]=0x00;
  pdu[p++]=0x02;pdu[p++]=0x01;pdu[p++]=0x00;
  memcpy(pdu + p, vbl, L); p += L;
  uint8_t body[160]; int m = 0;
  body[m++]=0x02;body[m++]=0x01;body[m++]=0x00;
  body[m++]=0x04;body[m++]=(uint8_t)comm.length(); memcpy(body + m, comm.c_str(), comm.length()); m += comm.length();
  body[m++]=0xA0;body[m++]=(uint8_t)p; memcpy(body + m, pdu, p); m += p;
  int f = 0; out[f++] = 0x30; out[f++] = (uint8_t)m; memcpy(out + f, body, m); f += m;
  return f;
}

void snmpCheck() {
  if (!ensureJoined()) return;
  String s = ui::textInput("Target IP", WiFi.gatewayIP().toString());
  IPAddress tgt; if (s.isEmpty() || !tgt.fromString(s)) return;
  const char* comms[] = {"public","private","community","manager","cisco"};
  String path = sdlog::beginCsv("snmp", "snmp", "time,ip,community,sysdescr");
  ui::LogPane pane("SNMP check");
  WiFiUDP udp; udp.begin(0);
  for (auto cm : comms) {
    if (pane.pumpExit()) break;
    uint8_t pkt[200]; int n = snmpBuild(pkt, String(cm));
    udp.beginPacket(tgt, 161); udp.write(pkt, n); udp.endPacket();
    uint32_t t0 = millis(); bool got = false; String descr;
    while (millis() - t0 < 900) {
      int sz = udp.parsePacket();
      if (sz > 0) {
        uint8_t rb[400]; int r = udp.read(rb, sz > 400 ? 400 : sz);
        int bestOff = -1, bestLen = 0;
        for (int i = 0; i < r - 2; ++i)
          if (rb[i] == 0x04) { int l = rb[i + 1]; if (l > bestLen && l < 200 && i + 2 + l <= r) { bestLen = l; bestOff = i + 2; } }
        if (bestOff >= 0) for (int i = 0; i < bestLen; ++i) { char c = rb[bestOff + i]; descr += (c >= 32 && c < 127) ? c : '.'; }
        got = true; break;
      }
      delay(5);
    }
    if (got) { sdlog::appendLine(path, clk::stamp() + "," + tgt.toString() + "," + cm + ",\"" + sanitize(descr) + "\"");
               session::bump("snmp"); pane.push(String(cm) + " OK " + descr.substring(0, 16)); }
    else pane.push(String(cm) + " no reply");
  }
  udp.stop();
  pane.status("`=back"); while (!pane.pumpExit()) delay(20);
}

// ---- default-credential check (HTTP Basic) --------------------------------
static String b64(const String& in) {
  static const char* t = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  String o; int val = 0, bits = -6;
  for (size_t i = 0; i < in.length(); ++i) {
    val = (val << 8) + (uint8_t)in[i]; bits += 8;
    while (bits >= 0) { o += t[(val >> bits) & 0x3F]; bits -= 6; }
  }
  if (bits > -6) o += t[((val << 8) >> (bits + 8)) & 0x3F];
  while (o.length() % 4) o += '=';
  return o;
}

void defaultCreds() {
  if (!ensureJoined()) return;
  String h = ui::textInput("Target IP (HTTP)", WiFi.gatewayIP().toString());
  IPAddress tgt; if (h.isEmpty() || !tgt.fromString(h)) return;
  const char* creds[] = {"admin:admin","admin:password","admin:","root:root",
                         "admin:1234","user:user","root:admin","admin:pass"};
  String path = sdlog::beginCsv("defcred", "defcred", "time,ip,cred,status");
  ui::LogPane pane("Default creds");
  for (auto cr : creds) {
    if (pane.pumpExit()) break;
    WiFiClient c; c.setTimeout(1);
    if (!c.connect(tgt, 80, 500)) { pane.push("connect fail"); break; }
    c.print("GET / HTTP/1.0\r\nHost: " + tgt.toString() + "\r\nUser-Agent: " + netid::userAgent() + "\r\nAuthorization: Basic " +
            b64(String(cr)) + "\r\n\r\n");
    uint32_t t0 = millis(); String resp;
    while (millis() - t0 < 800 && resp.length() < 64) { while (c.available()) resp += (char)c.read(); delay(5); }
    c.stop();
    String status = resp.substring(0, max(0, (int)resp.indexOf('\r')));
    bool ok = resp.indexOf(" 200") >= 0 || resp.indexOf(" 302") >= 0;
    sdlog::appendLine(path, clk::stamp() + "," + tgt.toString() + ",\"" + cr + "\",\"" + sanitize(status) + "\"");
    if (ok) { session::bump("defcred_hits"); pane.push(String("HIT ") + cr); }
    else pane.push(String(cr) + "  " + status.substring(0, 16));
  }
  pane.status("`=back"); while (!pane.pumpExit()) delay(20);
}

// ---- DNS reverse (PTR) sweep ----------------------------------------------
static String dnsReadName(const uint8_t* b, int r, int pos, int depth = 0) {
  String name; if (depth > 5) return name;
  while (pos >= 0 && pos < r) {
    uint8_t len = b[pos];
    if (len == 0) break;
    if ((len & 0xC0) == 0xC0) { int ptr = ((len & 0x3F) << 8) | b[pos + 1]; name += dnsReadName(b, r, ptr, depth + 1); return name; }
    pos++;
    for (int i = 0; i < len && pos < r; ++i) name += (char)b[pos++];
    name += '.';
  }
  return name;
}

void dnsRecon() {
  if (!ensureJoined()) return;
  IPAddress dns = WiFi.dnsIP(), me = WiFi.localIP();
  if ((uint32_t)dns == 0) { ui::toast("no DNS server", 1000); return; }
  String path = sdlog::beginCsv("dns", "dns_ptr", "time,ip,ptr");
  ui::LogPane pane("DNS reverse");
  WiFiUDP udp; udp.begin(0); int found = 0;
  uint32_t t0 = millis();
  for (int host = 1; host <= 254; ++host) {
    if (pane.pumpExit()) break;
    uint8_t q[80]; int n = 0;
    q[n++]=0x13;q[n++]=0x37; q[n++]=0x01;q[n++]=0x00; q[n++]=0x00;q[n++]=0x01;
    q[n++]=0;q[n++]=0; q[n++]=0;q[n++]=0; q[n++]=0;q[n++]=0;
    int octs[4] = { host, me[2], me[1], me[0] };
    for (int i = 0; i < 4; ++i) { String o = String(octs[i]); q[n++] = o.length(); for (size_t j = 0; j < o.length(); ++j) q[n++] = o[j]; }
    const char* ia = "in-addr"; q[n++] = 7; for (int i = 0; i < 7; ++i) q[n++] = ia[i];
    const char* ar = "arpa";    q[n++] = 4; for (int i = 0; i < 4; ++i) q[n++] = ar[i];
    q[n++] = 0; q[n++]=0x00;q[n++]=0x0C; q[n++]=0x00;q[n++]=0x01;
    udp.beginPacket(dns, 53); udp.write(q, n); udp.endPacket();
    uint32_t t0 = millis(); String name;
    while (millis() - t0 < 300) {
      int sz = udp.parsePacket();
      if (sz > 0) {
        uint8_t rb[400]; int r = udp.read(rb, sz > 400 ? 400 : sz);
        if (r > 12 && (rb[6] || rb[7])) {       // ANCOUNT > 0
          int pos = 12;                          // skip question name
          while (pos < r && rb[pos] != 0) { if ((rb[pos] & 0xC0) == 0xC0) { pos += 2; goto qdone; } pos += rb[pos] + 1; }
          pos++;                                 // null
        qdone:
          pos += 4;                              // qtype+qclass
          if (pos + 12 <= r) {                   // answer
            if ((rb[pos] & 0xC0) == 0xC0) pos += 2; else { while (pos < r && rb[pos] != 0) pos += rb[pos] + 1; pos++; }
            pos += 8;                            // type2 class2 ttl4
            int rdlen = (rb[pos] << 8) | rb[pos + 1]; pos += 2; (void)rdlen;
            name = dnsReadName(rb, r, pos);
          }
        }
        break;
      }
      delay(5);
    }
    if (name.length() > 1) {
      IPAddress ip(me[0], me[1], me[2], host);
      sdlog::appendLine(path, clk::stamp() + "," + ip.toString() + ",\"" + sanitize(name) + "\"");
      session::bump("dns_ptr"); found++;
      pane.push(ip.toString() + " " + name.substring(0, 22));
    }
    pane.progress(host, 254, t0, "ptr:" + String(found));
  }
  udp.stop();
  while (!pane.pumpExit()) delay(20);
}

}  // namespace mod
