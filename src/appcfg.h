// =============================================================================
//  appcfg.h - optional runtime config from /cardops/cardops.ini.
//  Lets an operator change engagement tag, rails, channel, brightness and LoRa
//  defaults per engagement WITHOUT recompiling. INI values override NVS prefs.
//  (Hardware pins stay compile-time in config.h.)
// =============================================================================
#pragma once
#include <Arduino.h>

struct AppCfg {
  String  op;         // operator tag
  String  engagement; // engagement / RoE id
  float   loraFreq;   // MHz
  uint8_t loraSF;
  String  stealthHost; // DHCP hostname presented in stealth mode (default Galaxy-S23)
};
extern AppCfg gCfg;

namespace appcfg {
void load();   // parse the INI (if present) and apply to gFlags + gCfg
}  // namespace appcfg
