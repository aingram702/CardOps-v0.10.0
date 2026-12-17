// =============================================================================
//  lora.cpp - SX1262 (Cap LoRa-1262) recon for IoT/LoRaWAN assessments.
//
//    * RSSI sweep  - step across a channel plan, read instantaneous RSSI, find
//                    active LoRa channels. Passive.
//    * Sniffer     - RX at a chosen freq/SF/BW/CR, log raw payloads + RSSI/SNR
//                    to SD. Passive.
//    * TX probe    - send a test frame (gated by gFlags.allowActive). Use only
//                    to assess a gateway/node you're authorized to transmit at,
//                    and mind regional duty-cycle / band rules in your RoE.
//
//  Antenna path on the Cap is enabled through a PI4IOE5V6408 IO expander on the
//  Cap's own I2C (G8/G9); SX1262 itself is on SPI with the Cardputer-Adv pins.
// =============================================================================
#include "modules.h"
#include "../ui.h"
#include "../sdlog.h"
#include "../config.h"
#include "../appcfg.h"
#include "../rtcclock.h"
#include "../session.h"
#include <Wire.h>
#include <SPI.h>
#include <RadioLib.h>

namespace mod {

// EU868 default channel plan + a couple of US/AU edges for scanning.
static const float kSweep[] = {
  868.1f, 868.3f, 868.5f, 867.1f, 867.3f, 867.5f, 867.7f, 867.9f,
  869.525f, 902.3f, 903.9f, 915.2f, 923.2f };
static const int kSweepN = sizeof(kSweep) / sizeof(kSweep[0]);

// The SX1262 shares the HSPI bus with the SD card (same SCK/MISO/MOSI, its own
// NSS). Build the radio lazily on sdlog's shared bus so there is exactly one
// SPIClass driving the peripheral.
static SX1262* s_radio = nullptr;

static volatile bool s_rxFlag = false;
static void IRAM_ATTR onDio1() { s_rxFlag = true; }

// PI4IOE5V6408 on the Cap's secondary I2C: drive P0 high to enable the antenna.
static void enableAntenna() {
  Wire1.begin(LORA_IOE_SDA, LORA_IOE_SCL, 400000);
  auto w = [](uint8_t reg, uint8_t val) {
    Wire1.beginTransmission(LORA_IOE_ADDR);
    Wire1.write(reg); Wire1.write(val); Wire1.endTransmission();
  };
  // reg0x03 direction (1=out), reg0x07 high-Z (0=drive), reg0x05 output (1=high)
  w(0x03, 0x01);
  w(0x07, 0x00);
  w(0x05, 0x01);
}

static bool loraBegin(float freq, float bw, uint8_t sf, uint8_t cr) {
  enableAntenna();
  sdlog::begin();                 // make sure the shared HSPI bus is attached
  if (!s_radio) {
    s_radio = new SX1262(new Module(LORA_NSS, LORA_IRQ, LORA_RST, LORA_BUSY,
                                    sdlog::spiBus(),
                                    SPISettings(2000000, MSBFIRST, SPI_MODE0)));
  }
  int st = s_radio->begin(freq, bw, sf, cr);    // syncword/power/preamble default
  if (st != RADIOLIB_ERR_NONE) return false;
  s_radio->setDio1Action(onDio1);
  return true;
}

// ----- RSSI sweep -----------------------------------------------------------
static void sweep() {
  if (!loraBegin(LORA_DEF_FREQ, LORA_DEF_BW, LORA_DEF_SF, LORA_DEF_CR)) {
    ui::toast("SX1262 init fail", 1200); return;
  }
  ui::LogPane pane("LoRa RSSI sweep");
  while (!pane.pumpExit()) {
    for (int i = 0; i < kSweepN; ++i) {
      if (pane.pumpExit()) break;
      s_radio->setFrequency(kSweep[i]);
      s_radio->startReceive();
      delay(12);
      float r = s_radio->getRSSI(false);   // instantaneous channel RSSI
      char line[40];
      snprintf(line, sizeof(line), "%.3f MHz  %6.1f dBm", kSweep[i], r);
      pane.push(String(line));
      pane.status(String(i + 1) + "/" + kSweepN + "  `=back");
    }
  }
}

// ----- packet sniffer -------------------------------------------------------
static void sniff() {
  // let operator set freq/SF (BW/CR default); defaults come from cardops.ini
  String fs = ui::textInput("Freq MHz", String(gCfg.loraFreq, 1));
  float freq = fs.isEmpty() ? gCfg.loraFreq : fs.toFloat();
  String sfs = ui::textInput("SF (7-12)", String(gCfg.loraSF));
  uint8_t sf = sfs.isEmpty() ? gCfg.loraSF : constrain(sfs.toInt(), 7, 12);

  if (!loraBegin(freq, LORA_DEF_BW, sf, LORA_DEF_CR)) { ui::toast("init fail",1200); return; }

  String path = sdlog::uniquePath("lora", "csv");
  String jpath = sdlog::jsonSibling(path);
  sdlog::appendLine(path, "time,freq,sf,rssi,snr,len,payload_hex");
  s_radio->startReceive();

  ui::LogPane pane("LoRa sniff");
  pane.push(String(freq, 2) + "MHz SF" + sf);
  uint32_t pkts = 0;
  for (;;) {
    if (pane.pumpExit()) break;
    if (s_rxFlag) {
      s_rxFlag = false;
      uint8_t buf[256]; int len = s_radio->getPacketLength();
      if (len > 0 && s_radio->readData(buf, len) == RADIOLIB_ERR_NONE) {
        if (len > (int)sizeof(buf)) len = sizeof(buf);
        String hx; char t[4];
        for (int i = 0; i < len; ++i) { snprintf(t, sizeof(t), "%02X", buf[i]); hx += t; }
        float rssi = s_radio->getRSSI(), snr = s_radio->getSNR();
        sdlog::appendLine(path, clk::stamp() + "," + String(freq,2) + "," + sf + "," +
                                String(rssi,1) + "," + String(snr,1) + "," + len + "," + hx);
        if (gFlags.jsonExport)
          sdlog::appendLine(jpath, "{\"ts\":\"" + clk::stamp() + "\",\"freq\":" + String(freq,2) +
            ",\"sf\":" + sf + ",\"rssi\":" + String(rssi,1) + ",\"snr\":" + String(snr,1) +
            ",\"len\":" + len + ",\"hex\":\"" + hx + "\"}");
        session::bump("lora_pkts");
        pkts++;
        pane.push(String(len) + "B " + String(rssi,0) + "dBm " + hx.substring(0, 16));
      }
      s_radio->startReceive();
    }
    pane.status("pkts:" + String(pkts) + "  `=back");
    delay(5);
  }
}

// ----- TX probe (gated) -----------------------------------------------------
static void txProbe() {
  if (!gFlags.allowActive) { ui::confirm("Blocked","Enable Active TX","in Settings (RoE)."); return; }
  String msg = ui::textInput("TX payload", "CardOps-probe");
  if (msg.isEmpty()) return;
  if (!ui::confirm("Transmit?", "mind duty-cycle/band", "authorized targets only")) return;
  if (!loraBegin(LORA_DEF_FREQ, LORA_DEF_BW, LORA_DEF_SF, LORA_DEF_CR)) { ui::toast("init fail",1200); return; }
  int st = s_radio->transmit(msg);
  ui::toast(st == RADIOLIB_ERR_NONE ? "sent" : "tx err", 1000);
  s_radio->startReceive();
}

void loraRecon() {
  for (;;) {
    int s = ui::menu("LoRa (SX1262)", {
      "RSSI sweep", "Packet sniff", "TX probe (gated)", "Back" });
    switch (s) {
      case 0: sweep();   break;
      case 1: sniff();   break;
      case 2: txProbe(); break;
      default: return;
    }
  }
}

static uint32_t le32(const uint8_t* p) {
  return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static String hexn(const uint8_t* b, int n) {
  String s; char t[4]; for (int i = 0; i < n; ++i) { snprintf(t, sizeof(t), "%02X", b[i]); s += t; } return s;
}

// ----- LoRaWAN PHY sniffer (field decode; no decryption) --------------------
void loraWan() {
  String fs = ui::textInput("Freq MHz", String(gCfg.loraFreq, 1));
  float freq = fs.isEmpty() ? gCfg.loraFreq : fs.toFloat();
  // LoRaWAN EU868 uplink defaults: SF7 BW125 CR4/5, public sync word 0x34.
  if (!loraBegin(freq, 125.0, 7, 5)) { ui::toast("init fail", 1200); return; }
  s_radio->setSyncWord(0x34);
  s_radio->startReceive();

  String path = sdlog::uniquePath("lorawan", "csv");
  sdlog::appendLine(path, "time,mtype,devaddr,fcnt,len,rssi,snr,hex");
  static const char* MT[] = {"JoinReq","JoinAcc","UnconfUp","UnconfDn","ConfUp","ConfDn","RFU","Prop"};

  ui::LogPane pane("LoRaWAN sniff");
  pane.push(String(freq, 2) + "MHz SF7");
  uint32_t pkts = 0;
  for (;;) {
    if (pane.pumpExit()) break;
    if (s_rxFlag) {
      s_rxFlag = false;
      uint8_t buf[256]; int len = s_radio->getPacketLength();
      if (len > 0 && s_radio->readData(buf, len) == RADIOLIB_ERR_NONE) {
        if (len > (int)sizeof(buf)) len = sizeof(buf);
        uint8_t mtype = (buf[0] >> 5) & 0x07;
        String devaddr = "-"; long fcnt = -1;
        if ((mtype >= 2 && mtype <= 5) && len >= 12) {        // data up/down
          uint8_t da[4] = { buf[4], buf[3], buf[2], buf[1] }; // DevAddr is LE
          devaddr = hexn(da, 4);
          fcnt = buf[6] | (buf[7] << 8);
        }
        float rssi = s_radio->getRSSI(), snr = s_radio->getSNR();
        sdlog::appendLine(path, clk::stamp() + "," + MT[mtype] + "," + devaddr + "," +
                                String(fcnt) + "," + len + "," + String(rssi,1) + "," +
                                String(snr,1) + "," + hexn(buf, len));
        session::bump("lorawan_pkts");
        pkts++;
        pane.push(String(MT[mtype]) + " " + devaddr + " fc" + String(fcnt));
      }
      s_radio->startReceive();
    }
    pane.status("pkts:" + String(pkts) + "  `=back");
    delay(5);
  }
  ui::toast("lorawan.csv saved", 900);
}

// ----- Meshtastic preset sniffer (LongFast: SF11 BW250, sync 0x2B) ----------
void meshSniff() {
  String fs = ui::textInput("Mesh freq MHz", String(gCfg.loraFreq, 3));
  float freq = fs.isEmpty() ? gCfg.loraFreq : fs.toFloat();
  if (!loraBegin(freq, 250.0, 11, 5)) { ui::toast("init fail", 1200); return; }
  s_radio->setSyncWord(0x2B);          // Meshtastic sync word
  s_radio->startReceive();

  String path = sdlog::uniquePath("mesh", "csv");
  sdlog::appendLine(path, "time,from,to,len,rssi,snr,hex");
  ui::LogPane pane("Meshtastic sniff");
  pane.push(String(freq, 3) + "MHz SF11/250");
  uint32_t pkts = 0;
  for (;;) {
    if (pane.pumpExit()) break;
    if (s_rxFlag) {
      s_rxFlag = false;
      uint8_t buf[256]; int len = s_radio->getPacketLength();
      if (len > 0 && s_radio->readData(buf, len) == RADIOLIB_ERR_NONE) {
        if (len > (int)sizeof(buf)) len = sizeof(buf);
        String from = "-", to = "-";
        if (len >= 16) {                    // Meshtastic header: to(4) from(4) ...
          to   = String(le32(buf), HEX);
          from = String(le32(buf + 4), HEX);
        }
        float rssi = s_radio->getRSSI(), snr = s_radio->getSNR();
        sdlog::appendLine(path, clk::stamp() + "," + from + "," + to + "," + len + "," +
                                String(rssi,1) + "," + String(snr,1) + "," + hexn(buf, len));
        session::bump("mesh_pkts");
        pkts++;
        pane.push(from + "->" + to + " " + String(len) + "B");
      }
      s_radio->startReceive();
    }
    pane.status("pkts:" + String(pkts) + "  `=back");
    delay(5);
  }
  ui::toast("mesh.csv saved", 900);
}

}  // namespace mod
