#include "prefs.h"
#include "config.h"
#include <Preferences.h>

namespace prefs {

static const char* NS = "cardops";

void load() {
  Preferences p;
  if (!p.begin(NS, /*readOnly=*/true)) return;
  gFlags.allowActive  = p.getBool("active",  gFlags.allowActive);
  gFlags.allowPortal  = p.getBool("portal",  gFlags.allowPortal);
  gFlags.fixedChannel = p.getUChar("chan",   gFlags.fixedChannel);
  gFlags.brightness   = p.getUChar("bri",    gFlags.brightness);
  gFlags.theme        = p.getUChar("theme",  gFlags.theme);
  p.end();
}

void save() {
  Preferences p;
  if (!p.begin(NS, /*readOnly=*/false)) return;
  p.putBool("active",  gFlags.allowActive);
  p.putBool("portal",  gFlags.allowPortal);
  p.putUChar("chan",   gFlags.fixedChannel);
  p.putUChar("bri",    gFlags.brightness);
  p.putUChar("theme",  gFlags.theme);
  p.end();
}

}  // namespace prefs
