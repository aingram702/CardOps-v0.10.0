// =============================================================================
//  assoc.cpp - client <-> AP association map (passive).
//  Watches data frames and resolves which STA is talking to which BSSID using
//  the ToDS/FromDS bits, building a dedup'd association table. Transmits nothing.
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

static portMUX_TYPE a_mux = portMUX_INITIALIZER_UNLOCKED;

struct Pair { uint8_t bssid[6]; uint8_t sta[6]; int8_t rssi; uint8_t ch; };
static const int kRing = 24;
static Pair s_ring[kRing];
static volatile int s_head = 0, s_tail = 0;
static volatile uint8_t s_ch = 1;

// dedup table of (bssid,sta) pairs
static const int kTbl = 160;
static Pair s_tbl[kTbl];
static int  s_tblN = 0;

static bool knownPair(const uint8_t* b, const uint8_t* s) {
  for (int i = 0; i < s_tblN; ++i)
    if (!memcmp(s_tbl[i].bssid, b, 6) && !memcmp(s_tbl[i].sta, s, 6)) return true;
  if (s_tblN < kTbl) { memcpy(s_tbl[s_tblN].bssid, b, 6); memcpy(s_tbl[s_tblN].sta, s, 6); s_tblN++; }
  return false;
}

static void IRAM_ATTR assocCb(void* buf, wifi_promiscuous_pkt_type_t type) {
  if (type != WIFI_PKT_DATA) return;
  auto* p = reinterpret_cast<wifi_promiscuous_pkt_t*>(buf);
  const uint8_t* pl = p->payload;
  if (p->rx_ctrl.sig_len < 24) return;
  bool toDS = pl[1] & 0x01, fromDS = pl[1] & 0x02;
  const uint8_t *bssid = nullptr, *sta = nullptr;
  const uint8_t* a1 = pl + 4; const uint8_t* a2 = pl + 10;
  if (toDS && !fromDS)      { bssid = a1; sta = a2; }
  else if (!toDS && fromDS) { bssid = a2; sta = a1; }
  else return;   // IBSS / WDS: skip
  // ignore broadcast/multicast STA
  if (sta[0] & 0x01) return;

  portENTER_CRITICAL_ISR(&a_mux);
  if (!knownPair(bssid, sta)) {
    int next = (s_head + 1) % kRing;
    if (next != s_tail) {
      memcpy(s_ring[s_head].bssid, bssid, 6);
      memcpy(s_ring[s_head].sta, sta, 6);
      s_ring[s_head].rssi = p->rx_ctrl.rssi;
      s_ring[s_head].ch = s_ch;
      s_head = next;
    }
  }
  portEXIT_CRITICAL_ISR(&a_mux);
}

static bool pop(Pair& out) {
  bool ok = false;
  portENTER_CRITICAL(&a_mux);
  if (s_tail != s_head) { out = s_ring[s_tail]; s_tail = (s_tail + 1) % kRing; ok = true; }
  portEXIT_CRITICAL(&a_mux);
  return ok;
}

static String mac6(const uint8_t* m) {
  char b[18];
  snprintf(b, sizeof(b), "%02X:%02X:%02X:%02X:%02X:%02X", m[0],m[1],m[2],m[3],m[4],m[5]);
  return String(b);
}

void assocMap() {
  s_head = s_tail = 0; s_tblN = 0;
  WiFi.mode(WIFI_STA);
  WiFi.disconnect(true, true);
  esp_wifi_set_promiscuous(false);
  wifi_promiscuous_filter_t filt = { .filter_mask = WIFI_PROMIS_FILTER_MASK_DATA };
  esp_wifi_set_promiscuous_filter(&filt);
  esp_wifi_set_promiscuous_rx_cb(&assocCb);
  esp_wifi_set_promiscuous(true);
  s_ch = gFlags.fixedChannel ? gFlags.fixedChannel : 1;
  esp_wifi_set_channel(s_ch, WIFI_SECOND_CHAN_NONE);

  String path = sdlog::uniquePath("assoc", "csv");
  sdlog::appendLine(path, "time,bssid,sta,ch,rssi");

  ui::LogPane pane("Assoc map");
  pane.push("STA <-> AP pairs...");
  uint32_t lastHop = 0, lastStat = 0;
  for (;;) {
    if (pane.pumpExit()) break;
    if (!gFlags.fixedChannel && millis() - lastHop > 300) {
      s_ch = (s_ch % 13) + 1;
      esp_wifi_set_channel(s_ch, WIFI_SECOND_CHAN_NONE);
      lastHop = millis();
    }
    Pair pr;
    while (pop(pr)) {
      sdlog::appendLine(path, clk::stamp() + "," + mac6(pr.bssid) + "," + mac6(pr.sta) +
                              "," + String(pr.ch) + "," + String(pr.rssi));
      session::bump("assoc_pairs");
      pane.push(mac6(pr.sta).substring(9) + " -> " + mac6(pr.bssid).substring(9));
    }
    if (millis() - lastStat > 400) {
      pane.status("c" + String(s_ch) + " pairs:" + String(s_tblN) + "  `=back");
      lastStat = millis();
    }
    delay(4);
  }
  esp_wifi_set_promiscuous(false);
  ui::toast("assoc.csv saved", 900);
}

}  // namespace mod
