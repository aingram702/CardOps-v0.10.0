// =============================================================================
//  session.h - per-session activity counters + rolling summary file.
//  Modules call bump() as they capture; flush() rewrites /cardops/summary.txt
//  (called when returning to the main menu). Gives a returning operator a quick
//  roll-up of what this power-on produced.
// =============================================================================
#pragma once
#include <Arduino.h>

namespace session {
void begin();                            // stamp a new session
void bump(const char* key, uint32_t n = 1);
void flush();                            // write summary.txt
}  // namespace session
