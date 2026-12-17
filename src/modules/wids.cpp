// =============================================================================
//  wids.cpp - passive wireless IDS: detect deauth/disassoc floods (and note
//  EAPOL activity) in the air. Transmits nothing.
//
//  Purpose on an engagement: verify the client's WIDS/blue-team actually sees a
//  deauth attack, spot a rogue actor jamming the air during your window, or
//  confirm your own deauth burst landed. Channel-hops unless a channel is
//  locked in Settings.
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

static portMUX_TYPE w_mux = portMUX_INITIALIZER_UNLOCKED;
static volatile uint32_t s_deauth = 0, s_disassoc = 0, s_windowHits = 0;

struct Evt { uint8_t src[6]; uint8_t dst[6]; uint8_t subtype; int8_t rssi; uint8_t ch; };
static const int kRing = 16;
static Evt s_ring[kRing];
static volatile int s_head = 0, s_tail = 0;
static volatile uint8_t s_ch = 1;

static void IRAM_ATTR widsCb(void* buf, wifi_promiscuous_pkt_type_t type) {
  if (type != WIFI_PKT_MGMT) return;
  auto* p = reinterpret_cast<wifi_promiscuous_pkt_t*>(buf);
  const uint8_t* pl = p->payload;
  uint8_t ftype   = (pl[0] >> 2) & 0x03;
  uint8_t subtype = (pl[0] >> 4) & 0x0F;
  if (ftype != 0) return;
  if (subtype != 0x0C && subtype != 0x0A) return;   // deauth=12, disassoc=10

  portENTER_CRITICAL_ISR(&w_mux);
  if (subtype == 0x0C) s_deauth++; else s_disassoc++;
  s_windowHits++;
  int next = (s_head + 1) % kRing;
  if (next != s_tail) {
    memcpy(s_ring[s_head].dst, pl + 4,  6);
    memcpy(s_ring[s_head].src, pl + 10, 6);
    s_ring[s_head].subtype = subtype;
    s_ring[s_head].rssi = p->rx_ctrl.rssi;
    s_ring[s_head].ch = s_ch;
    s_head = next;
  }
  portEXIT_CRITICAL_ISR(&w_mux);
}

static bool pop(Evt& out) {
  bool ok = false;
  portENTER_CRITICAL(&w_mux);
  if (s_tail != s_head) { out = s_ring[s_tail]; s_tail = (s_tail + 1) % kRing; ok = true; }
  portEXIT_CRITICAL(&w_mux);
  return ok;
}

static String mac6(const uint8_t* m) {
  char b[18];
  snprintf(b, sizeof(b), "%02X:%02X:%02X:%02X:%02X:%02X", m[0],m[1],m[2],m[3],m[4],m[5]);
  return String(b);
}

void wids() {
  s_deauth = s_disassoc = s_windowHits = 0; s_head = s_tail = 0;

  WiFi.mode(WIFI_STA);
  WiFi.disconnect(true, true);
  esp_wifi_set_promiscuous(false);
  wifi_promiscuous_filter_t filt = { .filter_mask = WIFI_PROMIS_FILTER_MASK_MGMT };
  esp_wifi_set_promiscuous_filter(&filt);
  esp_wifi_set_promiscuous_rx_cb(&widsCb);
  esp_wifi_set_promiscuous(true);

  s_ch = gFlags.fixedChannel ? gFlags.fixedChannel : 1;
  esp_wifi_set_channel(s_ch, WIFI_SECOND_CHAN_NONE);

  String path = sdlog::uniquePath("wids", "csv");
  String jpath = sdlog::jsonSibling(path);
  sdlog::appendLine(path, "time,type,src,dst,ch,rssi");

  ui::LogPane pane("WIDS: deauth watch");
  pane.push("listening...");
  uint32_t lastHop = 0, lastStat = 0, lastWindow = 0;
  uint32_t peakRate = 0;

  for (;;) {
    if (pane.pumpExit()) break;

    if (!gFlags.fixedChannel && millis() - lastHop > 300) {
      s_ch = (s_ch % 13) + 1;
      esp_wifi_set_channel(s_ch, WIFI_SECOND_CHAN_NONE);
      lastHop = millis();
    }

    Evt e;
    while (pop(e)) {
      const char* t = (e.subtype == 0x0C) ? "DEAUTH" : "DISASSOC";
      sdlog::appendLine(path, clk::stamp() + "," + t + "," + mac6(e.src) + "," +
                              mac6(e.dst) + "," + String(e.ch) + "," + String(e.rssi));
      if (gFlags.jsonExport)
        sdlog::appendLine(jpath, "{\"ts\":\"" + clk::stamp() + "\",\"type\":\"" + t +
          "\",\"src\":\"" + mac6(e.src) + "\",\"dst\":\"" + mac6(e.dst) + "\",\"ch\":" +
          e.ch + ",\"rssi\":" + e.rssi + "}");
      session::bump("wids_events");
      pane.push(String(t) + " c" + e.ch + " " + mac6(e.src).substring(9));
    }

    // 1-second attack-rate window -> flag floods
    if (millis() - lastWindow >= 1000) {
      uint32_t hits;
      portENTER_CRITICAL(&w_mux); hits = s_windowHits; s_windowHits = 0; portEXIT_CRITICAL(&w_mux);
      if (hits > peakRate) peakRate = hits;
      lastWindow = millis();
      if (hits >= 10) pane.push("** FLOOD " + String(hits) + "/s **");
    }

    if (millis() - lastStat > 400) {
      pane.status("c" + String(s_ch) + " dx:" + String(s_deauth) +
                  " ds:" + String(s_disassoc) + " peak:" + String(peakRate) + "/s  `=back");
      lastStat = millis();
    }
    delay(4);
  }

  esp_wifi_set_promiscuous(false);
  ui::toast("wids.csv saved", 900);
}

}  // namespace mod
