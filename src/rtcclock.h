// =============================================================================
//  rtcclock.h - software wall clock (the Cardputer has no RTC chip).
//  Seeded from GPS (UTC) or set manually; falls back to uptime when unset so
//  log timestamps are always monotonic.
// =============================================================================
#pragma once
#include <Arduino.h>

namespace clk {
void   setUTC(int y, int mo, int d, int h, int mi, int s);  // e.g. from GPS RMC
bool   isSet();
String stamp();   // "YYYY-MM-DDTHH:MM:SSZ" if set, else "+<ms>" uptime

// Set the clock from SNTP over an already-joined WLAN. Returns false if WiFi is
// not connected or no time was obtained within timeoutMs. Seeds the software
// clock just like setUTC(), so GPS is not required when the device is on a net.
bool   syncNtp(uint32_t timeoutMs = 6000);
}  // namespace clk
