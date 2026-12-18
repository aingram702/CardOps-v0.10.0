#include "rtcclock.h"
#include <time.h>
#include <WiFi.h>

namespace clk {

static bool     s_set = false;
static time_t   s_base = 0;      // epoch at s_baseMs
static uint32_t s_baseMs = 0;

void setUTC(int y, int mo, int d, int h, int mi, int s) {
  struct tm t = {};
  t.tm_year = y - 1900; t.tm_mon = mo - 1; t.tm_mday = d;
  t.tm_hour = h; t.tm_min = mi; t.tm_sec = s;
  time_t e = mktime(&t);          // treat as UTC (TZ not set on device)
  if (e <= 0) return;
  s_base = e; s_baseMs = millis(); s_set = true;
}

bool isSet() { return s_set; }

String stamp() {
  if (!s_set) return "+" + String(millis());
  time_t now = s_base + (time_t)((millis() - s_baseMs) / 1000);
  struct tm* g = gmtime(&now);
  char b[24];
  snprintf(b, sizeof(b), "%04d-%02d-%02dT%02d:%02d:%02dZ",
           g->tm_year + 1900, g->tm_mon + 1, g->tm_mday,
           g->tm_hour, g->tm_min, g->tm_sec);
  return String(b);
}

bool syncNtp(uint32_t timeoutMs) {
  if (WiFi.status() != WL_CONNECTED) return false;
  // UTC: zero offset, no DST. getLocalTime() then returns UTC fields.
  configTime(0, 0, "pool.ntp.org", "time.google.com", "time.cloudflare.com");
  struct tm t;
  if (!getLocalTime(&t, timeoutMs)) return false;
  if (t.tm_year + 1900 < 2024) return false;   // sanity: reject un-synced epoch
  setUTC(t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, t.tm_hour, t.tm_min, t.tm_sec);
  return true;
}

}  // namespace clk
