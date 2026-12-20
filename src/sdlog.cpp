#include "sdlog.h"
#include "config.h"
#include "appcfg.h"
#include "rtcclock.h"
#include <SD.h>
#include <SPI.h>

namespace sdlog {

static bool     s_mounted = false;
static bool     s_busBegun = false;
static uint32_t s_clockHz = 0;     // clock the card actually mounted at
static File     s_pcap;
static SPIClass s_spi(HSPI);   // shared by SD + LoRa Cap (same SCK/MISO/MOSI)

SPIClass& spiBus() {
  if (!s_busBegun) {
    s_spi.begin(SD_SCK_PIN, SD_MISO_PIN, SD_MOSI_PIN, SD_CS_PIN);
    s_busBegun = true;
  }
  return s_spi;
}

// The microSD shares the HSPI bus with the LoRa-1262 / CC1101 Cap. If any other
// device on that bus is left selected (CS low) the card will not enumerate, so
// drive every chip-select on the bus HIGH (deselected) before touching the SD.
static void deselectSharedBus() {
  const int cs[] = { SD_CS_PIN, LORA_NSS, CC1101_CS };
  for (size_t i = 0; i < sizeof(cs) / sizeof(cs[0]); ++i) {
    if (cs[i] >= 0) { pinMode(cs[i], OUTPUT); digitalWrite(cs[i], HIGH); }
  }
}

bool begin() {
  if (s_mounted) return true;
  deselectSharedBus();
  spiBus();   // ensure the HSPI pins are attached exactly once
  // Longer Cap traces on the shared bus often won't train at 25 MHz; fall back
  // through slower clocks (and fully reset the driver between tries) so a card
  // that the first attempt misses still mounts.
  static const uint32_t kSpeeds[] = { 25000000, 16000000, 10000000, 4000000 };
  for (size_t i = 0; i < sizeof(kSpeeds) / sizeof(kSpeeds[0]); ++i) {
    if (i) { SD.end(); delay(20); }           // reset half-open state before retry
    if (SD.begin(SD_CS_PIN, s_spi, kSpeeds[i])) {
      s_clockHz = kSpeeds[i];
      if (!SD.exists(LOG_ROOT)) SD.mkdir(LOG_ROOT);
      s_mounted = true;
      return true;
    }
  }
  s_mounted = false;
  return false;
}

bool remount() {
  s_mounted = false;
  SD.end();
  delay(30);
  return begin();
}

String cardInfo() {
  if (!s_mounted) return "none";
  const char* t;
  switch (SD.cardType()) {
    case CARD_MMC:  t = "MMC";  break;
    case CARD_SD:   t = "SDSC"; break;
    case CARD_SDHC: t = "SDHC"; break;
    default:        t = "SD";   break;
  }
  uint64_t mb = SD.cardSize() / (1024ULL * 1024ULL);
  char b[48];
  if (mb >= 1024)
    snprintf(b, sizeof(b), "%s %.1fG @%luM", t, mb / 1024.0,
             (unsigned long)(s_clockHz / 1000000));
  else
    snprintf(b, sizeof(b), "%s %luM @%luM", t, (unsigned long)mb,
             (unsigned long)(s_clockHz / 1000000));
  return String(b);
}

bool mounted() { return s_mounted; }

String uniquePath(const char* prefix, const char* ext) {
  for (int i = 0; i < 10000; ++i) {
    char buf[64];
    snprintf(buf, sizeof(buf), "%s/%s_%04d.%s", LOG_ROOT, prefix, i, ext);
    if (!SD.exists(buf)) return String(buf);
  }
  return String(LOG_ROOT) + "/" + prefix + "_overflow." + ext;
}

bool appendLine(const String& path, const String& line) {
  if (!s_mounted && !begin()) return false;
  File f = SD.open(path, FILE_APPEND);
  if (!f) return false;
  f.println(line);
  f.close();
  return true;
}

String beginCsv(const char* prefix, const char* schema, const String& header) {
  String path = uniquePath(prefix, "csv");
  appendLine(path, String("#cardops schema=") + schema + " v=1 fw=" CARDOPS_VERSION
                   " op=" + gCfg.op + " ts=" + clk::stamp());
  appendLine(path, header);
  return path;
}

uint64_t freeBytes() {
  if (!s_mounted) return 0;
  uint64_t t = SD.totalBytes(), u = SD.usedBytes();
  return t > u ? t - u : 0;
}

int fileCount() {
  if (!s_mounted) return 0;
  File dir = SD.open(LOG_ROOT);
  if (!dir) return 0;
  int n = 0;
  for (File e = dir.openNextFile(); e; e = dir.openNextFile()) {
    if (!e.isDirectory()) n++;
    e.close();
  }
  dir.close();
  return n;
}

bool pcapBusy() { return (bool)s_pcap; }

String jsonSibling(const String& csvPath) {
  int dot = csvPath.lastIndexOf('.');
  return (dot < 0 ? csvPath : csvPath.substring(0, dot)) + ".jsonl";
}

String jesc(const String& s) {
  String o; o.reserve(s.length() + 4);
  for (size_t i = 0; i < s.length(); ++i) {
    char c = s[i];
    if (c == '"' || c == '\\') { o += '\\'; o += c; }
    else if (c == '\n') o += "\\n";
    else if (c == '\r') {}
    else o += c;
  }
  return o;
}

// ----------------------------- pcap -----------------------------------------
#pragma pack(push, 1)
struct PcapGlobalHdr {
  uint32_t magic    = 0xa1b2c3d4;
  uint16_t ver_major = 2;
  uint16_t ver_minor = 4;
  int32_t  thiszone  = 0;
  uint32_t sigfigs   = 0;
  uint32_t snaplen   = 65535;
  uint32_t network   = 105;  // LINKTYPE_IEEE802_11
};
struct PcapRecHdr {
  uint32_t ts_sec;
  uint32_t ts_usec;
  uint32_t incl_len;
  uint32_t orig_len;
};
#pragma pack(pop)

bool pcapOpen(const String& path) {
  if (!s_mounted && !begin()) return false;
  s_pcap = SD.open(path, FILE_WRITE);
  if (!s_pcap) return false;
  PcapGlobalHdr gh;
  s_pcap.write(reinterpret_cast<uint8_t*>(&gh), sizeof(gh));
  s_pcap.flush();
  return true;
}

bool pcapWrite(const uint8_t* frame, uint16_t len) {
  if (!s_pcap) return false;
  uint32_t us = micros();
  PcapRecHdr rh{ us / 1000000u, us % 1000000u, len, len };
  s_pcap.write(reinterpret_cast<uint8_t*>(&rh), sizeof(rh));
  s_pcap.write(frame, len);
  return true;
}

void pcapClose() {
  if (s_pcap) { s_pcap.flush(); s_pcap.close(); }
}

}  // namespace sdlog
