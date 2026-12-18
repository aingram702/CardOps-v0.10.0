// =============================================================================
//  pktmon.cpp - general 802.11 capture to pcap on a locked channel.
//  Captures all frame types (mgmt/data/ctrl) for offline analysis in Wireshark.
//  Passive. Pick a channel; lock it (no hopping) so the capture is coherent.
// =============================================================================
#include "modules.h"
#include "../ui.h"
#include "../sdlog.h"
#include "../config.h"
#include <WiFi.h>
#include <esp_wifi.h>

namespace mod {

static portMUX_TYPE m_mux = portMUX_INITIALIZER_UNLOCKED;
struct PFrame { uint16_t len; uint8_t data[512]; };
static const int kQ = 12;
static PFrame s_q[kQ];
static volatile int s_qh = 0, s_qt = 0;
static volatile uint32_t s_seen = 0, s_dropped = 0;

// Live dedup tallies (computed in the drain loop, not the ISR): unique
// transmitter MACs (addr2 = "devices") and unique BSSIDs from mgmt frames
// (addr3 = "APs"). Gives an at-a-glance sense of how much is really out there.
static const int kTbl = 128;
static uint8_t s_devTbl[kTbl][6]; static int s_devN = 0;
static uint8_t s_apTbl[kTbl][6];  static int s_apN  = 0;

static bool tblSeen(uint8_t tbl[][6], int& n, const uint8_t* m) {
  for (int i = 0; i < n; ++i) if (memcmp(tbl[i], m, 6) == 0) return true;
  if (n < kTbl) memcpy(tbl[n++], m, 6);
  return false;
}

static void IRAM_ATTR pktCb(void* buf, wifi_promiscuous_pkt_type_t type) {
  auto* p = reinterpret_cast<wifi_promiscuous_pkt_t*>(buf);
  int len = p->rx_ctrl.sig_len;
  if (len <= 0) return;
  if (len > 512) len = 512;
  portENTER_CRITICAL_ISR(&m_mux);
  s_seen++;
  int next = (s_qh + 1) % kQ;
  if (next == s_qt) { s_dropped++; }
  else { s_q[s_qh].len = len; memcpy(s_q[s_qh].data, p->payload, len); s_qh = next; }
  portEXIT_CRITICAL_ISR(&m_mux);
}

static bool pop(PFrame& out) {
  bool ok = false;
  portENTER_CRITICAL(&m_mux);
  if (s_qt != s_qh) { out = s_q[s_qt]; s_qt = (s_qt + 1) % kQ; ok = true; }
  portEXIT_CRITICAL(&m_mux);
  return ok;
}

void pktMon() {
  uint8_t def = gTarget.set ? gTarget.channel : (gFlags.fixedChannel ? gFlags.fixedChannel : 1);
  String cs = ui::textInput("Channel 1-13", String(def));
  int ch = cs.isEmpty() ? def : constrain(cs.toInt(), 1, 13);

  s_qh = s_qt = 0; s_seen = s_dropped = 0; s_devN = s_apN = 0;
  WiFi.mode(WIFI_STA);
  WiFi.disconnect(true, true);
  esp_wifi_set_promiscuous(false);
  wifi_promiscuous_filter_t filt = { .filter_mask = WIFI_PROMIS_FILTER_MASK_ALL };
  esp_wifi_set_promiscuous_filter(&filt);
  esp_wifi_set_promiscuous_rx_cb(&pktCb);
  esp_wifi_set_promiscuous(true);
  esp_wifi_set_channel(ch, WIFI_SECOND_CHAN_NONE);

  String path = sdlog::uniquePath("capture", "pcap");
  if (!sdlog::pcapOpen(path)) { esp_wifi_set_promiscuous(false); ui::toast("pcap open fail", 1200); return; }

  ui::LogPane pane("Capture ch" + String(ch));
  pane.push("-> " + path);
  uint32_t written = 0, lastStat = 0;
  for (;;) {
    if (pane.pumpExit()) break;
    if (gCaptureDeadline && (int32_t)(millis() - gCaptureDeadline) >= 0) break;
    PFrame f;
    while (pop(f)) {
      sdlog::pcapWrite(f.data, f.len); written++;
      // tally unique devices/APs from the MAC header (addr2=+10, addr3=+16)
      if (f.len >= 16) {
        uint8_t ft = (f.data[0] >> 2) & 0x03;         // 0=mgmt 1=ctrl 2=data
        if (ft != 1) tblSeen(s_devTbl, s_devN, f.data + 10);        // transmitter
        if (ft == 0 && f.len >= 22) tblSeen(s_apTbl, s_apN, f.data + 16);  // BSSID
      }
    }
    if (millis() - lastStat > 400) {
      String rem;
      if (gCaptureDeadline) {
        uint32_t r = gCaptureDeadline > millis() ? (gCaptureDeadline - millis()) / 1000 : 0;
        rem = " t-" + String(r) + "s";
      }
      pane.status("pk:" + String(written) + " dev:" + String(s_devN) +
                  " ap:" + String(s_apN) + " drop:" + String(s_dropped) + rem);
      lastStat = millis();
    }
    delay(2);
  }
  esp_wifi_set_promiscuous(false);
  sdlog::pcapClose();
  ui::toast("capture.pcap saved", 900);
}

}  // namespace mod
