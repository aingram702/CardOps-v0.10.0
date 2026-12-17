// =============================================================================
//  gps.h - shared GNSS reader for the Cap LoRa-1262's GPS (NMEA over UART1).
//  One owner of UART1 for the whole firmware; modules call begin()+update().
// =============================================================================
#pragma once
#include <Arduino.h>

namespace gps {
void   begin();      // idempotent: start UART1 on the Cap GPS pins @ 9600
void   update();     // drain/parse available NMEA; call frequently in loops
bool   hasFix();
double lat();
double lon();
int    sats();
String csv();        // "lat,lon" with 6 decimals, or "," when no fix
}  // namespace gps
