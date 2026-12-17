// =============================================================================
//  prefs.h - persist RuntimeFlags across reboots in NVS (Preferences).
// =============================================================================
#pragma once

namespace prefs {
void load();   // populate gFlags from NVS (call once in setup, after begin)
void save();   // write current gFlags to NVS (call after a settings change)
}  // namespace prefs
