// =============================================================================
//  cc1101.cpp - CC1101 SubGHz (add-on cap). Frequency RSSI scan, packet RX to
//  SD, and (gated) TX of a hex buffer. Build: CARDOPS_WITH_CC1101.
//
//  *** WIRING / BUILD NOTE ***  There's no single standard CC1101 cap pinout -
//  set CC1101_CS / CC1101_GDO0 / CC1101_GDO2 in config.h for your board. The
//  CC1101 shares the HSPI bus with the SD card, so it's mutually exclusive with
//  the LoRa cap and heavy SD logging. If the ELECHOUSE lib/API breaks the build,
//  set -DCARDOPS_WITH_CC1101=0 (stub). TX is gated by the Active rail.
// =============================================================================
#include "../config.h"

#if CARDOPS_WITH_CC1101

#include "modules.h"
#include "../ui.h"
#include "../sdlog.h"
#include "../rtcclock.h"
#include "../session.h"
#include <ELECHOUSE_CC1101_SRC_DRV.h>

namespace mod {

static const float kFreqs[] = { 300.0f, 315.0f, 390.0f, 433.92f, 868.0f, 915.0f };
static const int   kFreqN = sizeof(kFreqs) / sizeof(kFreqs[0]);

static bool cc1101Init() {
  ELECHOUSE_cc1101.setSpiPin(LORA_SCK, LORA_MISO, LORA_MOSI, CC1101_CS);
  ELECHOUSE_cc1101.setGDO(CC1101_GDO0, CC1101_GDO2);
  ELECHOUSE_cc1101.Init();
  return ELECHOUSE_cc1101.getCC1101();   // SPI presence check
}

static void rssiScan() {
  if (!cc1101Init()) { ui::toast("CC1101 not found", 1200); return; }
  ELECHOUSE_cc1101.SetRx();
  ui::LogPane pane("CC1101 RSSI");
  while (!pane.pumpExit()) {
    for (int i = 0; i < kFreqN; ++i) {
      if (pane.pumpExit()) break;
      ELECHOUSE_cc1101.setMHZ(kFreqs[i]);
      delay(20);
      int rssi = ELECHOUSE_cc1101.getRssi();
      char line[40]; snprintf(line, sizeof(line), "%.2f MHz  %4d dBm", kFreqs[i], rssi);
      pane.push(String(line));
      pane.status("`=back");
    }
  }
}

static void rxCapture() {
  if (!cc1101Init()) { ui::toast("CC1101 not found", 1200); return; }
  String fs = ui::textInput("Freq MHz", "433.92");
  float f = fs.isEmpty() ? 433.92f : fs.toFloat();
  ELECHOUSE_cc1101.setMHZ(f);
  ELECHOUSE_cc1101.SetRx();
  String path = sdlog::beginCsv("subghz", "subghz", "time,freq,len,hex");
  ui::LogPane pane("CC1101 RX");
  pane.push(String(f, 2) + " MHz");
  uint32_t pkts = 0;
  for (;;) {
    if (pane.pumpExit()) break;
    if (ELECHOUSE_cc1101.CheckReceiveFlag()) {
      uint8_t buf[64];
      int len = ELECHOUSE_cc1101.ReceiveData(buf);
      if (len > 0) {
        String hx; char t[4];
        for (int i = 0; i < len && i < 64; ++i) { snprintf(t, sizeof(t), "%02X", buf[i]); hx += t; }
        sdlog::appendLine(path, clk::stamp() + "," + String(f, 2) + "," + len + "," + hx);
        session::bump("subghz_pkts"); pkts++;
        pane.push(String(len) + "B " + hx.substring(0, 20));
      }
    }
    pane.status("pkts:" + String(pkts) + "  `=back");
    delay(5);
  }
}

static void txBuf() {
  if (!gFlags.allowActive) { ui::confirm("Blocked","Enable Active TX","in Settings (RoE)."); return; }
  String fs = ui::textInput("Freq MHz", "433.92");
  float f = fs.isEmpty() ? 433.92f : fs.toFloat();
  String hx = ui::textInput("Payload hex", "");
  if (hx.length() < 2 || hx.length() % 2) { ui::toast("bad hex", 1000); return; }
  if (!ui::confirm("Transmit?", "mind local RF rules", "authorized only")) return;
  if (!cc1101Init()) { ui::toast("CC1101 not found", 1200); return; }
  uint8_t buf[64]; int n = hx.length() / 2; if (n > 64) n = 64;
  for (int i = 0; i < n; ++i) buf[i] = strtol(hx.substring(i*2, i*2+2).c_str(), nullptr, 16);
  ELECHOUSE_cc1101.setMHZ(f);
  ELECHOUSE_cc1101.SetTx();
  ELECHOUSE_cc1101.SendData(buf, n);
  ELECHOUSE_cc1101.SetRx();
  session::bump("subghz_tx");
  ui::toast(("sent " + String(n) + "B").c_str(), 900);
}

void cc1101Menu() {
  for (;;) {
    int s = ui::menu("CC1101 SubGHz", {
      "RSSI freq scan", "RX capture", "TX hex (gated)", "Back" });
    if (s == 0) rssiScan();
    else if (s == 1) rxCapture();
    else if (s == 2) txBuf();
    else return;
  }
}

}  // namespace mod

#else
#include "modules.h"
#include "../ui.h"
namespace mod { void cc1101Menu() { ui::toast("CC1101 disabled in build", 1000); } }
#endif  // CARDOPS_WITH_CC1101
