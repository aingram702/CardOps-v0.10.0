#include "sdlog.h"
#include "config.h"
#include "appcfg.h"
#include "rtcclock.h"
#include <SD.h>
#include <SPI.h>

namespace sdlog {

static bool  s_mounted = false;
static bool  s_busBegun = false;
static File  s_pcap;
static SPIClass s_spi(HSPI);   // shared by SD + LoRa Cap (same SCK/MISO/MOSI)

SPIClass& spiBus() {
  if (!s_busBegun) {
    s_spi.begin(SD_SCK_PIN, SD_MISO_PIN, SD_MOSI_PIN, SD_CS_PIN);
    s_busBegun = true;
  }
  return s_spi;
}

bool begin() {
  if (s_mounted) return true;
  spiBus();   // ensure the HSPI pins are attached exactly once
  // Cardputer SD is happiest at a conservative clock on the shared bus.
  if (!SD.begin(SD_CS_PIN, s_spi, 25000000)) {
    s_mounted = false;
    return false;
  }
  if (!SD.exists(LOG_ROOT)) SD.mkdir(LOG_ROOT);
  s_mounted = true;
  return true;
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
