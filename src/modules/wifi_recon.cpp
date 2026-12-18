// =============================================================================
//  wifi_recon.cpp - passive promiscuous sniffer for presence assessment.
//  Captures probe REQUESTS (client devices looking for networks) and the SSIDs
//  they leak, plus unique station MACs seen. Transmits nothing. Channel-hops
//  unless a fixed channel is locked in Settings.
//
//  Use case: "who / how many devices are present at this location", preferred-
//  network leakage, rogue/for-eval device discovery.  All 802.11 parsing is
//  read-only off the monitor callback.
// =============================================================================
#include "modules.h"
#include "../ui.h"
#include "../sdlog.h"
#include "../config.h"
#include "../gps.h"
#include "../rtcclock.h"
#include "../session.h"
#include <WiFi.h>
#include <esp_wifi.h>

namespace mod {

// ---- 802.11 frame headers (subset we parse) --------------------------------
typedef struct {
  uint16_t frame_ctrl;
  uint16_t duration;
  uint8_t  addr1[6];   // RA / dest
  uint8_t  addr2[6];   // TA / source (the client, for probe req)
  uint8_t  addr3[6];   // BSSID
  uint16_t seq_ctrl;
} __attribute__((packed)) mac_hdr_t;

// ---- shared capture state (written in WiFi task, read in UI task) ----------
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static volatile uint32_t s_probeCount = 0;
static volatile uint32_t s_uniqueCount = 0;

struct Hit { uint8_t mac[6]; char ssid[33]; int8_t rssi; };
static const int   kRing = 24;
static Hit         s_ring[kRing];
static volatile int s_head = 0, s_tail = 0;   // single-producer/consumer ring

// dedup table of station MACs (presence count)
static const int   kMacTbl = 256;
static uint8_t     s_macs[kMacTbl][6];
static int         s_macN = 0;

static bool macSeen(const uint8_t* m) {
  for (int i = 0; i < s_macN; ++i)
    if (memcmp(s_macs[i], m, 6) == 0) return true;
  if (s_macN < kMacTbl) { memcpy(s_macs[s_macN++], m, 6); }
  return false;
}

static void IRAM_ATTR sniffer(void* buf, wifi_promiscuous_pkt_type_t type) {
  if (type != WIFI_PKT_MGMT) return;
  auto* p = reinterpret_cast<wifi_promiscuous_pkt_t*>(buf);
  const uint8_t* pl = p->payload;
  const mac_hdr_t* h = reinterpret_cast<const mac_hdr_t*>(pl);
  uint8_t subtype = (h->frame_ctrl >> 4) & 0x0F;
  uint8_t ftype   = (h->frame_ctrl >> 2) & 0x03;
  if (ftype != 0 || subtype != 4) return;   // only probe requests

  // SSID element sits right after the 24-byte header: id(0)=0, then len.
  const uint8_t* ie = pl + 24;
  char ssid[33] = {0};
  if (ie[0] == 0x00) {
    uint8_t len = ie[1];
    if (len > 32) len = 32;
    memcpy(ssid, ie + 2, len);
  }

  portENTER_CRITICAL_ISR(&s_mux);
  s_probeCount++;
  if (!macSeen(h->addr2)) s_uniqueCount++;
  int next = (s_head + 1) % kRing;
  if (next != s_tail) {
    memcpy(s_ring[s_head].mac, h->addr2, 6);
    strncpy(s_ring[s_head].ssid, ssid, 32);
    s_ring[s_head].rssi = p->rx_ctrl.rssi;
    s_head = next;
  }
  portEXIT_CRITICAL_ISR(&s_mux);
}

static bool popHit(Hit& out) {
  bool ok = false;
  portENTER_CRITICAL(&s_mux);
  if (s_tail != s_head) { out = s_ring[s_tail]; s_tail = (s_tail + 1) % kRing; ok = true; }
  portEXIT_CRITICAL(&s_mux);
  return ok;
}

static String macStr(const uint8_t* m) {
  char b[18];
  snprintf(b, sizeof(b), "%02X:%02X:%02X:%02X:%02X:%02X", m[0],m[1],m[2],m[3],m[4],m[5]);
  return String(b);
}

void wifiRecon() {
  // reset state
  s_probeCount = s_uniqueCount = 0; s_head = s_tail = 0; s_macN = 0;

  WiFi.mode(WIFI_STA);
  WiFi.disconnect(true, true);
  esp_wifi_set_promiscuous(false);
  wifi_promiscuous_filter_t filt = { .filter_mask = WIFI_PROMIS_FILTER_MASK_MGMT };
  esp_wifi_set_promiscuous_filter(&filt);
  esp_wifi_set_promiscuous_rx_cb(&sniffer);
  esp_wifi_set_promiscuous(true);

  gps::begin();
  String path = sdlog::beginCsv("probes", "probe_req", "time,sta_mac,rssi,probed_ssid,lat,lon");
  String jpath = sdlog::jsonSibling(path);

  ui::LogPane pane("Recon: probe req");
  uint8_t ch = gFlags.fixedChannel ? gFlags.fixedChannel : 1;
  uint32_t lastHop = 0, lastStat = 0;
  esp_wifi_set_channel(ch, WIFI_SECOND_CHAN_NONE);

  for (;;) {
    if (pane.pumpExit()) break;
    if (gCaptureDeadline && (int32_t)(millis() - gCaptureDeadline) >= 0) break;
    gps::update();

    // channel hop (2.4 GHz, 1..13) unless locked
    if (!gFlags.fixedChannel && millis() - lastHop > 250) {
      ch = (ch % 13) + 1;
      esp_wifi_set_channel(ch, WIFI_SECOND_CHAN_NONE);
      lastHop = millis();
    }

    Hit h;
    while (popHit(h)) {
      String ssid = strlen(h.ssid) ? String(h.ssid) : String("<broadcast>");
      sdlog::appendLine(path, clk::stamp() + "," + macStr(h.mac) + "," +
                              String(h.rssi) + "," + ssid + "," + gps::csv());
      if (gFlags.jsonExport)
        sdlog::appendLine(jpath, "{\"ts\":\"" + clk::stamp() + "\",\"sta\":\"" + macStr(h.mac) +
          "\",\"rssi\":" + h.rssi + ",\"ssid\":\"" + sdlog::jesc(ssid) + "\",\"gps\":\"" + gps::csv() + "\"}");
      session::bump("probes");
      char line[42];
      snprintf(line, sizeof(line), "%s %4d %s",
               macStr(h.mac).substring(9).c_str(), h.rssi, ssid.c_str());
      pane.push(String(line));
    }

    if (millis() - lastStat > 400) {
      String rem;
      if (gCaptureDeadline) {
        uint32_t r = gCaptureDeadline > millis() ? (gCaptureDeadline - millis()) / 1000 : 0;
        rem = " t-" + String(r) + "s";
      }
      pane.status("ch" + String(ch) + " u:" + String(s_uniqueCount) +
                  " t:" + String(s_probeCount) + rem + "  `=back");
      lastStat = millis();
    }
    delay(5);
  }

  esp_wifi_set_promiscuous(false);
  ui::toast("Saved probes.csv", 900);
}

}  // namespace mod
