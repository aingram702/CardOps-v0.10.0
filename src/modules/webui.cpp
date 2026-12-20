// =============================================================================
//  webui.cpp - SoftAP remote console. Serves a small dashboard over a private
//  WPA2 access point so a phone/laptop can, without pulling the SD card:
//    * watch live device status (battery, SD, GPS, clock, flags, AP clients)
//    * run a passive WiFi scan and see the results
//    * browse and download loot files
//    * read the session summary
//    * change SAFE settings (brightness, theme, JSON export, channel lock)
//    * sync the clock from the browser's time
//    * edit cardops.ini
//
//  SAFETY: the console is deliberately passive. It cannot remotely arm or fire
//  anything that transmits or writes - no deauth, captive portal, LoRa/SubGHz
//  TX, RFID/NFC writes or emulation, and no BadUSB. Those keep their on-device
//  engagement rails and physical confirm, so a browser (or anyone who joins the
//  AP) can never trigger a DoS / bystander-affecting action remotely.
//
//  Access is gated two ways: the AP is WPA2 with a per-device password, and the
//  console itself requires a one-time token shown on the device screen.
// =============================================================================
#include "modules.h"
#include "../ui.h"
#include "../sdlog.h"
#include "../config.h"
#include "../appcfg.h"
#include "../prefs.h"
#include "../rtcclock.h"
#include "../gps.h"
#include "../netid.h"
#include <M5Cardputer.h>
#include <WiFi.h>
#include <WebServer.h>
#include <SD.h>
#include <time.h>
#include <esp_system.h>   // esp_random()

namespace mod {

static WebServer s_web(80);
static String    s_tok;       // per-session console token (shown on device)
static uint32_t  s_boot = 0;

// ---- helpers ---------------------------------------------------------------
static String jesc(const String& s) {
  String o;
  for (size_t i = 0; i < s.length(); ++i) {
    char c = s[i];
    if (c == '"' || c == '\\') { o += '\\'; o += c; }
    else if (c == '\n')        { o += "\\n"; }
    else if ((uint8_t)c < 0x20) { /* drop control chars */ }
    else o += c;
  }
  return o;
}

static bool authed() {
  if (s_web.arg("k") == s_tok && s_tok.length()) return true;
  s_web.send(403, "application/json", "{\"err\":\"auth\"}");
  return false;
}

static const char* encName(wifi_auth_mode_t m) {
  switch (m) {
    case WIFI_AUTH_OPEN:            return "OPEN";
    case WIFI_AUTH_WEP:             return "WEP";
    case WIFI_AUTH_WPA_PSK:         return "WPA";
    case WIFI_AUTH_WPA2_PSK:        return "WPA2";
    case WIFI_AUTH_WPA_WPA2_PSK:    return "WPA/2";
    case WIFI_AUTH_WPA3_PSK:        return "WPA3";
    case WIFI_AUTH_WPA2_WPA3_PSK:   return "WPA2/3";
    case WIFI_AUTH_WPA2_ENTERPRISE: return "WPA2-E";
    default:                        return "?";
  }
}

// ---- page -----------------------------------------------------------------
static const char PAGE[] PROGMEM = R"HTML(<!doctype html><html><head>
<meta name=viewport content='width=device-width,initial-scale=1'>
<title>CardOps console</title><style>
:root{--bg:#0b0f0c;--card:#121a15;--fg:#d6f5d6;--dim:#6d8a6d;--acc:#19c37d;--warn:#ff5b5b;--line:#1f2d24}
*{box-sizing:border-box}body{font-family:system-ui,sans-serif;margin:0;background:var(--bg);color:var(--fg)}
header{padding:12px 16px;background:var(--card);border-bottom:1px solid var(--line);position:sticky;top:0}
header b{color:var(--acc)}.sub{color:var(--dim);font-size:12px}
main{padding:12px;max-width:760px;margin:0 auto}
.note{background:#1a140c;border:1px solid #4a3a1a;color:#e8c98a;padding:8px 10px;border-radius:8px;font-size:12px;margin-bottom:12px}
.grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(120px,1fr));gap:8px}
.card{background:var(--card);border:1px solid var(--line);border-radius:10px;padding:10px}
.card .k{color:var(--dim);font-size:11px;text-transform:uppercase;letter-spacing:.04em}
.card .v{font-size:18px;margin-top:2px}
h3{margin:18px 0 8px;font-size:14px;color:var(--acc)}
button{background:var(--acc);color:#04170e;border:0;border-radius:8px;padding:8px 12px;font-weight:600;cursor:pointer}
button.sec{background:#1d2a22;color:var(--fg);border:1px solid var(--line)}
table{width:100%;border-collapse:collapse;font-size:13px}td,th{text-align:left;padding:5px 6px;border-bottom:1px solid var(--line)}
th{color:var(--dim);font-weight:600}a{color:var(--acc);text-decoration:none}
.row{display:flex;gap:8px;flex-wrap:wrap;align-items:center}
input[type=range]{vertical-align:middle}textarea{width:100%;height:120px;background:#0a0e0b;color:var(--fg);border:1px solid var(--line);border-radius:8px;padding:8px}
pre{background:#0a0e0b;border:1px solid var(--line);border-radius:8px;padding:10px;overflow:auto;font-size:12px}
</style></head><body>
<header><b>CardOps</b> remote console <span class=sub id=fw></span></header>
<main>
<div class=note>Passive admin only. Active TX, captive portal, RFID/NFC writes and BadUSB must be armed on the device itself.</div>

<div class=grid id=stat></div>

<h3>Settings (safe)</h3>
<div class=row>
 <button class=sec onclick="theme()">Toggle theme</button>
 <label class=sub>Bright <input type=range min=20 max=255 id=br onchange="setv('bright',this.value)"></label>
 <label class=sub><input type=checkbox id=js onchange="setv('json',this.checked?1:0)"> JSON export</label>
 <label class=sub>Ch lock <select id=ch onchange="setv('chan',this.value)"></select></label>
 <button class=sec onclick="syncClock()">Sync clock from browser</button>
</div>

<h3>WiFi scan <button onclick="scan()">Scan now</button></h3>
<table id=aps><thead><tr><th>SSID</th><th>BSSID</th><th>Ch</th><th>RSSI</th><th>Enc</th></tr></thead><tbody></tbody></table>

<h3>Loot <button class=sec onclick="loot()">Refresh</button></h3>
<table id=files><thead><tr><th>File</th><th>Size</th></tr></thead><tbody></tbody></table>

<h3>Session summary <button class=sec onclick="summ()">Load</button></h3>
<pre id=sum>-</pre>

<h3>cardops.ini</h3>
<form method=POST action="/cfg?k=%K%"><textarea name=ini id=ini></textarea><br><button>Save</button></form>
</main>
<script>
const K="%K%";
const U=(p)=>p+(p.indexOf('?')<0?'?':'&')+'k='+K;
const q=(id)=>document.getElementById(id);
function human(b){b=+b;return b>1048576?(b/1048576).toFixed(1)+'M':b>1024?(b/1024).toFixed(1)+'K':b+'B';}
let CUR={};
async function status(){
 try{const r=await fetch(U('/api/status'));const s=await r.json();CUR=s;
  q('fw').textContent='fw '+s.fw+(s.op?'  ·  '+s.op:'');
  const g=[['Battery',(s.bat<0?'n/a':s.bat+'%')+(s.chg?' chg':'')],
   ['SD free',s.sdfree+' MB'],['Loot',s.loot+' files'],
   ['GPS',s.gps?('fix '+s.sats+'sat'):'no fix'],
   ['Clock',s.clk],['Uptime',s.up+'s'],['AP clients',s.clients],
   ['Rails','A:'+(s.active?'on':'off')+' P:'+(s.portal?'on':'off')],
   ['Theme',s.theme?'stealth':'bench'],['Ch lock',s.chan?s.chan:'hop']];
  q('stat').innerHTML=g.map(x=>`<div class=card><div class=k>${x[0]}</div><div class=v>${x[1]}</div></div>`).join('');
  q('br').value=s.bright;q('js').checked=!!s.json;
  if(!q('ch').options.length){let o='<option value=0>hop</option>';for(let i=1;i<=13;i++)o+=`<option value=${i}>${i}</option>`;q('ch').innerHTML=o;}
  q('ch').value=s.chan;
 }catch(e){}
}
async function setv(f,v){await fetch(U('/api/set?field='+f+'&val='+encodeURIComponent(v)),{method:'POST'});status();}
async function theme(){await setv('theme',CUR.theme?0:1);}
async function syncClock(){await fetch(U('/api/clock?epoch='+Math.floor(Date.now()/1000)),{method:'POST'});status();}
async function scan(){const b=q('aps').querySelector('tbody');b.innerHTML='<tr><td colspan=5 class=sub>scanning…</td></tr>';
 try{const r=await fetch(U('/api/scan'));const a=await r.json();
  b.innerHTML=a.length?a.map(x=>`<tr><td>${x.ssid||'<em class=sub>(hidden)</em>'}</td><td class=sub>${x.bssid}</td><td>${x.ch}</td><td>${x.rssi}</td><td>${x.enc}</td></tr>`).join(''):'<tr><td colspan=5 class=sub>none</td></tr>';
 }catch(e){b.innerHTML='<tr><td colspan=5 class=sub>scan failed</td></tr>';}}
async function loot(){const b=q('files').querySelector('tbody');
 const r=await fetch(U('/api/loot'));const a=await r.json();
 b.innerHTML=a.map(x=>`<tr><td><a href="${U('/dl?f='+encodeURIComponent(x.n))}">${x.n}</a></td><td class=sub>${human(x.sz)}</td></tr>`).join('')||'<tr><td colspan=2 class=sub>empty</td></tr>';}
async function summ(){const r=await fetch(U('/api/summary'));q('sum').textContent=await r.text();}
async function initCfg(){try{const r=await fetch(U('/api/ini'));q('ini').value=await r.text();}catch(e){}}
status();loot();initCfg();setInterval(status,2500);
</script></body></html>)HTML";

static const char LOGIN[] PROGMEM = R"HTML(<!doctype html><html><head>
<meta name=viewport content='width=device-width,initial-scale=1'><title>CardOps</title>
<style>body{font-family:system-ui,sans-serif;background:#0b0f0c;color:#d6f5d6;display:flex;height:100vh;margin:0;align-items:center;justify-content:center}
form{background:#121a15;border:1px solid #1f2d24;padding:24px;border-radius:12px;text-align:center}
input{font-size:20px;letter-spacing:.3em;text-align:center;padding:8px;border-radius:8px;border:1px solid #1f2d24;background:#0a0e0b;color:#d6f5d6;width:160px}
button{margin-top:12px;background:#19c37d;color:#04170e;border:0;border-radius:8px;padding:8px 16px;font-weight:600}
b{color:#19c37d}</style></head><body>
<form method=GET action="/"><div><b>CardOps</b> console</div>
<p style=color:#6d8a6d;font-size:13px>Enter the token shown on the device</p>
<input name=k autofocus inputmode=latin autocomplete=off><br><button>Unlock</button></form>
</body></html>)HTML";

// ---- handlers --------------------------------------------------------------
static void handleRoot() {
  if (s_web.arg("k") == s_tok && s_tok.length()) {
    String html = FPSTR(PAGE);
    html.replace("%K%", s_tok);
    s_web.send(200, "text/html", html);
  } else {
    s_web.send(200, "text/html", String(FPSTR(LOGIN)));
  }
}

static void handleStatus() {
  if (!authed()) return;
  int bat = M5.Power.getBatteryLevel();
  gps::update();
  String j = "{";
  j += "\"fw\":\"" CARDOPS_VERSION "\",";
  j += "\"op\":\"" + jesc(gCfg.op) + "\",";
  j += "\"bat\":" + String(bat) + ",";
  j += "\"chg\":" + String(M5.Power.isCharging() ? 1 : 0) + ",";
  j += "\"sdfree\":" + String((uint32_t)(sdlog::freeBytes() / (1024ULL * 1024ULL))) + ",";
  j += "\"loot\":" + String(sdlog::fileCount()) + ",";
  j += "\"gps\":" + String(gps::hasFix() ? 1 : 0) + ",";
  j += "\"sats\":" + String(gps::sats()) + ",";
  j += "\"clk\":\"" + clk::stamp() + "\",";
  j += "\"up\":" + String((millis() - s_boot) / 1000) + ",";
  j += "\"clients\":" + String(WiFi.softAPgetStationNum()) + ",";
  j += "\"active\":" + String(gFlags.allowActive ? 1 : 0) + ",";
  j += "\"portal\":" + String(gFlags.allowPortal ? 1 : 0) + ",";
  j += "\"json\":" + String(gFlags.jsonExport ? 1 : 0) + ",";
  j += "\"chan\":" + String(gFlags.fixedChannel) + ",";
  j += "\"theme\":" + String(gFlags.theme) + ",";
  j += "\"bright\":" + String(gFlags.brightness);
  j += "}";
  s_web.send(200, "application/json", j);
}

static void handleScan() {
  if (!authed()) return;
  int n = WiFi.scanNetworks(false, true);   // sync, include hidden
  String j = "[";
  for (int i = 0; i < n && i < 40; ++i) {
    if (i) j += ",";
    j += "{\"ssid\":\"" + jesc(WiFi.SSID(i)) + "\",";
    j += "\"bssid\":\"" + WiFi.BSSIDstr(i) + "\",";
    j += "\"ch\":" + String(WiFi.channel(i)) + ",";
    j += "\"rssi\":" + String(WiFi.RSSI(i)) + ",";
    j += "\"enc\":\"" + String(encName(WiFi.encryptionType(i))) + "\"}";
  }
  j += "]";
  WiFi.scanDelete();
  s_web.send(200, "application/json", j);
}

static void handleLoot() {
  if (!authed()) return;
  String j = "[";
  File dir = SD.open(LOG_ROOT);
  bool first = true;
  if (dir) {
    for (File e = dir.openNextFile(); e; e = dir.openNextFile()) {
      if (!e.isDirectory()) {
        String nm = e.name(); nm = nm.substring(nm.lastIndexOf('/') + 1);
        if (!first) j += ",";
        j += "{\"n\":\"" + jesc(nm) + "\",\"sz\":" + String((uint32_t)e.size()) + "}";
        first = false;
      }
      e.close();
    }
    dir.close();
  }
  j += "]";
  s_web.send(200, "application/json", j);
}

static void handleSummary() {
  if (!authed()) return;
  File f = SD.open(LOG_ROOT "/summary.txt", FILE_READ);
  if (!f) { s_web.send(200, "text/plain", "(no summary yet)"); return; }
  s_web.streamFile(f, "text/plain");
  f.close();
}

static void handleIni() {
  if (!authed()) return;
  File f = SD.open(LOG_ROOT "/cardops.ini", FILE_READ);
  if (!f) { s_web.send(200, "text/plain", ""); return; }
  s_web.streamFile(f, "text/plain");
  f.close();
}

// SAFE settings only - nothing here transmits, writes a tag, or emulates.
static void handleSet() {
  if (!authed()) return;
  String field = s_web.arg("field");
  int    val   = s_web.arg("val").toInt();
  if (field == "bright")      { gFlags.brightness = (uint8_t)constrain(val, 10, 255); ui::applyTheme(); }
  else if (field == "theme")  { gFlags.theme = val ? 1 : 0; ui::applyTheme(); }
  else if (field == "json")   { gFlags.jsonExport = val ? true : false; }
  else if (field == "chan")   { gFlags.fixedChannel = (uint8_t)constrain(val, 0, 13); }
  else { s_web.send(400, "application/json", "{\"err\":\"field\"}"); return; }
  prefs::save();
  s_web.send(200, "application/json", "{\"ok\":1}");
}

static void handleClock() {
  if (!authed()) return;
  time_t epoch = (time_t)strtoul(s_web.arg("epoch").c_str(), nullptr, 10);
  if (epoch < 1700000000UL) { s_web.send(400, "application/json", "{\"err\":\"epoch\"}"); return; }
  struct tm g; gmtime_r(&epoch, &g);
  clk::setUTC(g.tm_year + 1900, g.tm_mon + 1, g.tm_mday, g.tm_hour, g.tm_min, g.tm_sec);
  s_web.send(200, "application/json", "{\"ok\":1}");
}

static void handleDl() {
  if (!authed()) return;
  String f = s_web.arg("f");
  if (f.indexOf("..") >= 0 || f.indexOf('/') >= 0) { s_web.send(400, "text/plain", "bad name"); return; }
  String path = String(LOG_ROOT) + "/" + f;
  File file = SD.open(path, FILE_READ);
  if (!file) { s_web.send(404, "text/plain", "not found"); return; }
  s_web.streamFile(file, "application/octet-stream");
  file.close();
}

static void handleCfg() {
  if (!authed()) return;
  String ini = s_web.arg("ini");
  File f = SD.open(LOG_ROOT "/cardops.ini", FILE_WRITE);
  if (f) { f.print(ini); f.close(); }
  s_web.sendHeader("Location", "/?k=" + s_tok, true);
  s_web.send(303, "text/plain", "saved");
}

// ---- module entry ----------------------------------------------------------
void webUi() {
  if (!sdlog::begin()) { ui::toast("no SD - System>remount (FAT32?)", 1600); return; }
  s_boot = millis();

  // AP password derived from MAC: stable per-device, not an open network.
  uint8_t mac[6]; WiFi.macAddress(mac);
  char pw[16]; snprintf(pw, sizeof(pw), "cardops%02X%02X", mac[4], mac[5]);
  // One-time console token shown on the device (second factor over the AP PSK).
  char tok[7]; snprintf(tok, sizeof(tok), "%06X", (unsigned)(esp_random() & 0xFFFFFF));
  s_tok = tok;

  // AP_STA so /api/scan can enumerate nearby APs without tearing down our AP.
  // In stealth the AP wears the Samsung profile too (phone-style SSID, and the
  // AP MAC already derives from the spoofed Samsung base set at boot).
  WiFi.mode(WIFI_AP_STA);
  WiFi.setHostname(netid::hostname());
  const char* ssid = netid::apSsid();
  WiFi.softAP(ssid, pw);
  IPAddress ip = WiFi.softAPIP();
  gps::begin();

  s_web.on("/",            handleRoot);
  s_web.on("/api/status",  handleStatus);
  s_web.on("/api/scan",    handleScan);
  s_web.on("/api/loot",    handleLoot);
  s_web.on("/api/summary", handleSummary);
  s_web.on("/api/ini",     handleIni);
  s_web.on("/api/set",     HTTP_POST, handleSet);
  s_web.on("/api/clock",   HTTP_POST, handleClock);
  s_web.on("/dl",          handleDl);
  s_web.on("/cfg",         HTTP_POST, handleCfg);
  s_web.begin();

  ui::LogPane pane("Web console");
  pane.push("SSID " + String(ssid));
  pane.push("pass " + String(pw));
  pane.push("token " + s_tok);
  pane.push("http://" + ip.toString());
  if (netid::stealth()) pane.push("profile Samsung " + netid::macStr(1));
  uint32_t lastStat = 0;
  for (;;) {
    if (pane.pumpExit()) break;
    s_web.handleClient();
    if (millis() - lastStat > 500) {
      pane.status("clients:" + String(WiFi.softAPgetStationNum()) + "  token " + s_tok + "  `=back");
      lastStat = millis();
    }
    delay(2);
  }
  s_web.stop();
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_STA);
  s_tok = "";
  ui::toast("console stopped", 900);
}

}  // namespace mod
