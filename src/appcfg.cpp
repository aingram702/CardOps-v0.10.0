#include "appcfg.h"
#include "config.h"
#include "sdlog.h"
#include <SD.h>

AppCfg gCfg = { CARDOPS_OPERATOR, CARDOPS_ENGAGEMENT, LORA_DEF_FREQ, LORA_DEF_SF };

namespace appcfg {

static bool truthy(const String& v) {
  String s = v; s.trim(); s.toLowerCase();
  return s == "1" || s == "true" || s == "on" || s == "yes";
}

void load() {
  if (!sdlog::begin()) return;
  File f = SD.open(LOG_ROOT "/cardops.ini", FILE_READ);
  if (!f) return;
  while (f.available()) {
    String line = f.readStringUntil('\n');
    line.trim();
    if (line.isEmpty() || line[0] == ';' || line[0] == '#' || line[0] == '[') continue;
    int eq = line.indexOf('=');
    if (eq < 0) continue;
    String k = line.substring(0, eq); k.trim(); k.toLowerCase();
    String v = line.substring(eq + 1); v.trim();
    if      (k == "operator")   gCfg.op = v;
    else if (k == "engagement") gCfg.engagement = v;
    else if (k == "brightness") gFlags.brightness = constrain(v.toInt(), 10, 255);
    else if (k == "channel")    gFlags.fixedChannel = constrain(v.toInt(), 0, 13);
    else if (k == "active")     gFlags.allowActive = truthy(v);
    else if (k == "portal")     gFlags.allowPortal = truthy(v);
    else if (k == "json")       gFlags.jsonExport = truthy(v);
    else if (k == "theme")    { String t = v; t.toLowerCase(); gFlags.theme = (t == "stealth" || t == "1") ? 1 : 0; }
    else if (k == "lora_freq")  gCfg.loraFreq = v.toFloat();
    else if (k == "lora_sf")    gCfg.loraSF = constrain(v.toInt(), 7, 12);
    else if (k == "stealth_host") gCfg.stealthHost = v;
  }
  f.close();
}

}  // namespace appcfg
