#include "session.h"
#include "config.h"
#include "sdlog.h"
#include "appcfg.h"
#include "rtcclock.h"
#include <SD.h>
#include <vector>

namespace session {

struct Count { String key; uint32_t n; };
static std::vector<Count> s_counts;
static String s_started;

void begin() {
  s_counts.clear();
  s_started = clk::stamp();
}

void bump(const char* key, uint32_t n) {
  for (auto& c : s_counts) if (c.key == key) { c.n += n; return; }
  s_counts.push_back({ String(key), n });
}

void flush() {
  if (!sdlog::begin()) return;
  File f = SD.open(LOG_ROOT "/summary.txt", FILE_WRITE);  // overwrite
  if (!f) return;
  f.println("CardOps session summary");
  f.println("operator="   + gCfg.op);
  f.println("engagement=" + gCfg.engagement);
  f.println("started="    + s_started);
  f.println("updated="    + clk::stamp());
  f.println("--- counts ---");
  for (auto& c : s_counts) { f.print(c.key); f.print('='); f.println(c.n); }
  f.flush(); f.close();
}

}  // namespace session
