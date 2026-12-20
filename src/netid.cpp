#include "netid.h"
#include "config.h"
#include "appcfg.h"
#include <WiFi.h>
#include <esp_wifi.h>
#include <esp_mac.h>   // esp_base_mac_addr_set, esp_efuse_mac_get_default, esp_read_mac

namespace netid {

// Confirmed Samsung Electronics Co.,Ltd IEEE MA-L OUIs (phones/tablets).
static const uint8_t kOUI[][3] = {
  { 0x8C, 0xB0, 0xE9 },
  { 0xC8, 0x41, 0x8A },
  { 0x84, 0xEE, 0xE4 },
  { 0xA8, 0xEE, 0x67 },
  { 0x00, 0x12, 0xFB },
};
static const int kNOUI = sizeof(kOUI) / sizeof(kOUI[0]);

// Galaxy S23 (SM-S911B), Chrome on Android 14 - matches the Galaxy-S23 hostname.
static const char* UA_SAMSUNG =
  "Mozilla/5.0 (Linux; Android 14; SM-S911B) AppleWebKit/537.36 "
  "(KHTML, like Gecko) Chrome/120.0.0.0 Mobile Safari/537.36";
static const char* UA_PLAIN = "CardOps/" CARDOPS_VERSION;

static uint8_t s_factory[6];
static bool    s_haveFactory = false;
static bool    s_stealth = false;
static String  s_host;

// Samsung OUI + this device's own lower 3 bytes: stable per device, and a
// generic Samsung device rather than a clone of a specific handset.
static void samsungMac(uint8_t out[6]) {
  uint8_t f[6]; esp_efuse_mac_get_default(f);
  const uint8_t* o = kOUI[f[5] % kNOUI];
  out[0] = o[0] & ~0x01;   // force unicast (I/G bit clear); Samsung OUIs already are
  out[1] = o[1];
  out[2] = o[2];
  out[3] = f[3];
  out[4] = f[4];
  out[5] = f[5];
}

// esp_base_mac_addr_set() installs a RAM override that esp_read_mac() and every
// subsequent esp_wifi_init() derive STA/SoftAP MACs from, so it survives the
// mode/off/on cycles the modules do without needing a per-call hook.
static void applyBase() {
  uint8_t m[6];
  if (s_stealth) samsungMac(m);
  else           memcpy(m, s_factory, 6);
  esp_base_mac_addr_set(m);
}

static void pickHost() {
  if (s_stealth)
    s_host = gCfg.stealthHost.length() ? gCfg.stealthHost : String("Galaxy-S23");
  else
    s_host = "cardops";
}

void begin() {
  if (!s_haveFactory) { esp_efuse_mac_get_default(s_factory); s_haveFactory = true; }
  s_stealth = (gFlags.theme == 1);
  pickHost();
  applyBase();
  WiFi.setHostname(s_host.c_str());
}

void refresh() {
  bool want = (gFlags.theme == 1);
  if (want == s_stealth) { WiFi.setHostname(s_host.c_str()); return; }
  s_stealth = want;
  pickHost();
  applyBase();
  WiFi.setHostname(s_host.c_str());
  // Force a clean radio reinit so the new base MAC takes effect now, but only
  // when nothing is actively using the radio (we are normally in a menu here).
  if (WiFi.getMode() == WIFI_MODE_NULL ||
      (WiFi.status() != WL_CONNECTED && WiFi.softAPgetStationNum() == 0)) {
    WiFi.mode(WIFI_OFF);   // next module's WiFi.mode() reinitialises from the new base
  }
}

bool        stealth()   { return s_stealth; }
const char* userAgent() { return s_stealth ? UA_SAMSUNG : UA_PLAIN; }
const char* apSsid()    { return s_stealth ? "Galaxy-S23" : "CardOps-Admin"; }
const char* hostname()  { return s_host.c_str(); }

String macStr(int ifx) {
  uint8_t m[6];
  esp_read_mac(m, ifx == 1 ? ESP_MAC_WIFI_SOFTAP : ESP_MAC_WIFI_STA);
  char b[18];
  snprintf(b, sizeof(b), "%02X:%02X:%02X:%02X:%02X:%02X",
           m[0], m[1], m[2], m[3], m[4], m[5]);
  return String(b);
}

}  // namespace netid
