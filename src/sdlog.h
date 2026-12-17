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

// JSON export helpers: jsonSibling("/cardops/scan_0001.csv") ->
// "/cardops/scan_0001.jsonl"; jesc() escapes a value for embedding in JSON.
String jsonSibling(const String& csvPath);
String jesc(const String& s);

// ---- pcap helpers (DLT_IEEE802_11 = 105) for handshake capture -------------
bool pcapOpen(const String& path);
bool pcapWrite(const uint8_t* frame, uint16_t len);
void pcapClose();

}  // namespace sdlog
