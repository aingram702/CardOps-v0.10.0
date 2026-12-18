// =============================================================================
//  wifi_hidden.cpp - reveal cloaked (hidden) SSIDs. Passive.
//  Hidden APs omit their SSID in beacons, but the name leaks in probe
//  responses and in (re)association requests from clients. We track which
//  BSSIDs advertise hidden and resolve their SSID when it appears elsewhere.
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

static portMUX_TYPE hd_mux = portMUX_INITIALIZER_UNLOCKED;
struct Hit { uint8_t bssid[6]; char ssid[33]; char src[6]; };
static const int kRing = 16;
static Hit s_ring[kRing];
static volatile int s_head = 0, s_tail = 0;
static volatile uint8_t s_ch = 1;

// pull an SSID element starting at `ie`; returns len (0 = empty/hidden)
static int ssidAt(const uint8_t* pl, int len, int off, char* out) {
  out[0] = 0;
  if (off + 2 > len) return -1;
  if (pl[off] != 0x00) return -1;          // first IE must be SSID (id 0)
  int sl = pl[off + 1];
  if (sl == 0) return 0;                    // hidden / broadcast
  if (sl > 32) sl = 32;
  if (off + 2 + sl > len) return -1;
  bool allNull = true;
  for (int i = 0; i < sl; ++i) { out[i] = pl[off + 2 + i]; if (out[i]) allNull = false; }
  out[sl] = 0;
  return allNull ? 0 : sl;
}

static void push(const uint8_t* bssid, const char* ssid, const char* src) {
  int next = (s_head + 1) % kRing;
  if (next == s_tail) return;
  memcpy(s_ring[s_head].bssid, bssid, 6);
  strncpy(s_ring[s_head].ssid, ssid, 32); s_ring[s_head].ssid[32] = 0;
  strncpy(s_ring[s_head].src, src, 5);  s_ring[s_head].src[5] = 0;
  s_head = next;
}

static void IRAM_ATTR hidCb(void* buf, wifi_promiscuous_pkt_type_t type) {
  if (type != WIFI_PKT_MGMT) return;
  auto* p = reinterpret_cast<wifi_promiscuous_pkt_t*>(buf);
  const uint8_t* pl = p->payload;
  int len = p->rx_ctrl.sig_len;
  uint8_t ftype = (pl[0] >> 2) & 0x03, subtype = (pl[0] >> 4) & 0x0F;
  if (ftype != 0) return;
  const uint8_t* a3 = pl + 16;              // BSSID (addr3)
  char ssid[33];
  int off, sl;
  if (subtype == 5) { off = 36; }           // probe response
  else if (subtype == 0) { off = 28; }      // association request
  else if (subtype == 2) { off = 34; }      // reassociation request
  else return;
  sl = ssidAt(pl, len, off, ssid);
  if (sl <= 0) return;                        // only act on a revealed name
  const char* src = (subtype == 5) ? "presp" : (subtype == 0 ? "assoc" : "reasc");
  portENTER_CRITICAL_ISR(&hd_mux);
  push(a3, ssid, src);
  portEXIT_CRITICAL_ISR(&hd_mux);
}

static bool pop(Hit& out) {
  bool ok = false;
  portENTER_CRITICAL(&hd_mux);
  if (s_tail != s_head) { out = s_ring[s_tail]; s_tail = (s_tail + 1) % kRing; ok = true; }
  portEXIT_CRITICAL(&hd_mux);
  return ok;
}

static String mac6(const uint8_t* m) {
  char b[18];
  snprintf(b, sizeof(b), "%02X:%02X:%02X:%02X:%02X:%02X", m[0],m[1],m[2],m[3],m[4],m[5]);
  return String(b);
}

void hiddenReveal() {
  s_head = s_tail = 0;
  WiFi.mode(WIFI_STA); WiFi.disconnect(true, true);
  esp_wifi_set_promiscuous(false);
  wifi_promiscuous_filter_t filt = { .filter_mask = WIFI_PROMIS_FILTER_MASK_MGMT };
  esp_wifi_set_promiscuous_filter(&filt);
  esp_wifi_set_promiscuous_rx_cb(&hidCb);
  esp_wifi_set_promiscuous(true);
  s_ch = gFlags.fixedChannel ? gFlags.fixedChannel : 1;
  esp_wifi_set_channel(s_ch, WIFI_SECOND_CHAN_NONE);

  String path = sdlog::beginCsv("hidden", "hidden_ssid", "time,bssid,ssid,source");

  ui::LogPane pane("Hidden SSID reveal");
  pane.push("listening for leaks...");
  uint32_t lastHop = 0, lastStat = 0, found = 0;
  for (;;) {
    if (pane.pumpExit()) break;
    if (!gFlags.fixedChannel && millis() - lastHop > 300) {
      s_ch = (s_ch % 13) + 1;
      esp_wifi_set_channel(s_ch, WIFI_SECOND_CHAN_NONE);
      lastHop = millis();
    }
    Hit h;
    while (pop(h)) {
      sdlog::appendLine(path, clk::stamp() + "," + mac6(h.bssid) + ",\"" + h.ssid + "\"," + h.src);
      session::bump("hidden_ssids");
      found++;
      pane.push(String(h.ssid) + " (" + h.src + ")");
    }
    if (millis() - lastStat > 400) {
      pane.status("c" + String(s_ch) + " found:" + String(found) + "  `=back");
      lastStat = millis();
    }
    delay(4);
  }
  esp_wifi_set_promiscuous(false);
  ui::toast("hidden.csv saved", 900);
}

}  // namespace mod
