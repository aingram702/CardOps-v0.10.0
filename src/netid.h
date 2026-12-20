// =============================================================================
//  netid.h - network identity / blend-in profile.
//
//  In stealth mode the device presents the fingerprint of a Samsung Android
//  phone to anyone watching the air / wire during an authorized engagement:
//    * WiFi MAC (STA + SoftAP) uses a real Samsung IEEE OUI
//    * DHCP hostname looks like a Galaxy handset
//    * outbound HTTP uses a current Samsung-Chrome User-Agent
//    * the admin AP (web console) advertises a phone-style SSID
//
//  The spoofed MAC is a Samsung OUI + THIS device's own lower 3 bytes - it reads
//  as "a Samsung device" without cloning any specific real phone (so it can't be
//  mistaken for, or misattributed to, a particular person's handset).
//
//  Identity follows the display theme: stealth = Samsung profile, bench = the
//  device's real MAC and a neutral "cardops" hostname.
// =============================================================================
#pragma once
#include <Arduino.h>

namespace netid {

// Call once at boot AFTER prefs::load()/appcfg::load() and BEFORE any WiFi use.
void begin();
// Re-apply after the stealth theme is toggled at runtime.
void refresh();

bool        stealth();        // true when the Samsung profile is active
const char* userAgent();      // UA string to send on outbound HTTP
const char* apSsid();         // SoftAP SSID for the web console
const char* hostname();       // DHCP hostname we present
String      macStr(int ifx);  // current MAC, ifx 0=STA 1=SoftAP (for display)

}  // namespace netid
