// =============================================================================
//  sdlog.h - microSD mount + append/pcap logging helpers
// =============================================================================
#pragma once
#include <Arduino.h>
#include <SPI.h>

namespace sdlog {

// Mount the Cardputer microSD on the shared SPI bus. Safe to call repeatedly.
bool begin();
bool mounted();

// The single HSPI bus object shared by the SD card and the LoRa Cap (they are
// wired to the same SCK/MISO/MOSI, with separate chip-selects). Call begin()
// once before using it so the pins are attached.
SPIClass& spiBus();

// Ensure LOG_ROOT exists and return a timestamped unique path inside it, e.g.
// "/cardops/scan_0007.csv".  `ext` has no dot.
String uniquePath(const char* prefix, const char* ext);

// Append a line (adds '\n'). Opens/closes each call - resilient to yanked cards.
bool appendLine(const String& path, const String& line);

// Create a new unique CSV, write a schema-stamp preamble line
//   "#cardops schema=<schema> v=1 fw=<version> op=<op> ts=<stamp>"
// followed by the column header, and return the path. Host-side tools skip the
// leading '#' line, so the column layout and firmware version travel with every
// capture and never have to be guessed. (pcap and the WiGLE wardrive CSV keep
// their own fixed formats and do not use this.)
String beginCsv(const char* prefix, const char* schema, const String& header);

// Free space on the mounted card, in bytes (0 if not mounted). Slow-ish.
uint64_t freeBytes();
// Count of regular files directly under LOG_ROOT (0 if not mounted). Slow-ish.
int fileCount();
// True while a pcap capture file is open (so the UI can avoid slow SD stat
// calls that would stall the capture).
bool pcapBusy();

// Force a fresh re-initialisation of the card (SD.end() then begin()). Use when
// a card was inserted after boot or the first mount missed. Returns mounted().
bool remount();

// Human-readable card descriptor, e.g. "SDHC 29.7G @16M" (type, size, mount
// clock), or "none" when not mounted. For the System-info diagnostic.
String cardInfo();

// JSON export helpers: jsonSibling("/cardops/scan_0001.csv") ->
// "/cardops/scan_0001.jsonl"; jesc() escapes a value for embedding in JSON.
String jsonSibling(const String& csvPath);
String jesc(const String& s);

// ---- pcap helpers (DLT_IEEE802_11 = 105) for handshake capture -------------
bool pcapOpen(const String& path);
bool pcapWrite(const uint8_t* frame, uint16_t len);
void pcapClose();

}  // namespace sdlog
