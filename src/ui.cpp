#include "ui.h"
#include "config.h"
#include "sdlog.h"
#include "gps.h"
#include "prefs.h"
#include "netid.h"
#include <M5Cardputer.h>

namespace ui {

// Palette is theme-driven (see applyTheme); not constexpr so it can be swapped.
static uint16_t C_BG   = 0x0000;  // black
static uint16_t C_FG   = 0xFFFF;  // white
static uint16_t C_ACC  = 0x07E0;  // green (selection / header bar)
static uint16_t C_DIM  = 0x8410;  // grey
static uint16_t C_WARN = 0xF800;  // red
static constexpr int ROW_H = 14;
static constexpr int ROWS  = 7;   // visible list rows under the header

static constexpr uint8_t STEALTH_BRIGHT = 35;   // dim backlight for drop-box use

void applyTheme() {
  if (gFlags.theme == 1) {           // stealth: dim, red-on-black (night/covert)
    C_BG = 0x0000; C_FG = 0xF800; C_ACC = 0x8000; C_DIM = 0x4000; C_WARN = 0xFFE0;
    M5Cardputer.Display.setBrightness(STEALTH_BRIGHT);
  } else {                           // bench: bright white/green
    C_BG = 0x0000; C_FG = 0xFFFF; C_ACC = 0x07E0; C_DIM = 0x8410; C_WARN = 0xF800;
    M5Cardputer.Display.setBrightness(gFlags.brightness);
  }
}

void cycleTheme() { gFlags.theme = gFlags.theme ? 0 : 1; applyTheme(); netid::refresh(); }
int  theme()      { return gFlags.theme; }

void begin() {
  auto& d = M5Cardputer.Display;
  d.setRotation(1);
  d.setFont(&fonts::Font0);
  d.setTextSize(1);
  applyTheme();
  d.fillScreen(C_BG);
}

char readKey() {
  M5Cardputer.update();
  if (!M5Cardputer.Keyboard.isChange()) return 0;
  if (!M5Cardputer.Keyboard.isPressed()) return 0;
  auto st = M5Cardputer.Keyboard.keysState();
  if (st.enter) return '\r';
  if (st.del)   return KEY_BACK;    // DEL also acts as Back
  for (auto c : st.word) return c;  // first printable key this frame
  return 0;
}

void header(const char* title) {
  auto& d = M5Cardputer.Display;
  d.fillScreen(C_BG);
  d.fillRect(0, 0, SCR_W, 16, C_ACC);
  d.setTextColor(C_BG, C_ACC);
  d.setCursor(4, 4);
  d.print(title);

  // --- right-aligned status: [G][A][P][S]  NN% ---
  // Battery read is cached (ADC read is comparatively slow and header() redraws
  // a lot in live panes).
  static uint32_t s_batT = 0; static int s_bat = -1; static bool s_chg = false;
  if (s_batT == 0 || millis() - s_batT > 5000) {
    s_bat = M5.Power.getBatteryLevel();
    s_chg = M5.Power.isCharging();
    s_batT = millis();
  }
  char pct[8];
  if (s_bat < 0) snprintf(pct, sizeof(pct), "--");
  else           snprintf(pct, sizeof(pct), "%s%d%%", s_chg ? "+" : "", s_bat);
  int x = SCR_W - 4 - (int)strlen(pct) * 6;
  d.setCursor(x, 4);
  d.setTextColor(C_BG, C_ACC);
  d.print(pct);

  // flags just left of the battery number
  x -= 10;
  auto flag = [&](char c, bool on) {
    if (!on) return;
    d.setCursor(x, 4); d.print(c); x -= 7;
  };
  flag('S', sdlog::mounted());
  flag('P', gFlags.allowPortal);
  flag('A', gFlags.allowActive);
  flag('G', gps::hasFix());

  // SD free (MB) + loot file count, left of the flags. These are slow SD calls,
  // so cache them (and never run them mid-pcap-capture, where a stall drops
  // frames). Each token is skipped if it would collide with the title text.
  static uint32_t s_stT = 0; static uint32_t s_freeMB = 0; static int s_loot = -1;
  if (sdlog::mounted() && !sdlog::pcapBusy() &&
      (s_stT == 0 || millis() - s_stT > 15000)) {
    s_freeMB = (uint32_t)(sdlog::freeBytes() / (1024ULL * 1024ULL));
    s_loot   = sdlog::fileCount();
    s_stT    = millis();
  }
  int titleEnd = 4 + (int)strlen(title) * 6 + 6;
  auto token = [&](const String& t) {
    int tw = (int)t.length() * 6;
    if (x - tw < titleEnd) return;   // would overrun the title: drop it
    x -= tw;
    d.setCursor(x, 4);
    d.print(t);
    x -= 4;
  };
  if (sdlog::mounted()) {
    if (s_loot >= 0) token("L" + String(s_loot));
    token(String(s_freeMB) + "M");
  }

  d.setTextColor(C_FG, C_BG);
}

int menu(const char* title, const std::vector<String>& items, int start) {
  auto& d = M5Cardputer.Display;
  int sel = constrain(start, 0, (int)items.size() - 1);
  int top = 0;
  for (;;) {
    if (sel < top) top = sel;
    if (sel >= top + ROWS) top = sel - ROWS + 1;

    header(title);
    for (int i = 0; i < ROWS && (top + i) < (int)items.size(); ++i) {
      int idx = top + i;
      int y = 18 + i * ROW_H;
      bool on = (idx == sel);
      if (on) { d.fillRect(0, y - 1, SCR_W, ROW_H, C_ACC); d.setTextColor(C_BG, C_ACC); }
      else    { d.setTextColor(C_FG, C_BG); }
      d.setCursor(6, y + 2);
      d.print(on ? "> " : "  ");
      d.print(items[idx]);
    }
    // scrollbar hint
    if ((int)items.size() > ROWS) {
      int barH = max(6, SCR_H * ROWS / (int)items.size());
      int barY = 18 + (SCR_H - 24) * top / (int)items.size();
      d.fillRect(SCR_W - 3, barY, 3, barH, C_DIM);
    }

    char k = 0;
    while (!(k = readKey())) delay(5);
    if (k == KEY_UP)        sel = (sel == 0) ? items.size() - 1 : sel - 1;
    else if (k == KEY_DOWN) sel = (sel + 1) % items.size();
    else if (k == '\r')     return sel;
    else if (k == KEY_BACK) return -1;
    else if (k == 'b') { cycleTheme(); prefs::save(); }  // global stealth toggle
  }
}

void toast(const char* msg, uint16_t ms) {
  auto& d = M5Cardputer.Display;
  int w = strlen(msg) * 6 + 16;
  int x = (SCR_W - w) / 2, y = SCR_H / 2 - 10;
  d.fillRoundRect(x, y, w, 20, 4, C_DIM);
  d.setTextColor(C_FG, C_DIM);
  d.setCursor(x + 8, y + 6);
  d.print(msg);
  d.setTextColor(C_FG, C_BG);
  delay(ms);
}

bool confirm(const char* title, const char* line1, const char* line2) {
  header(title);
  auto& d = M5Cardputer.Display;
  d.setTextColor(C_WARN, C_BG);
  d.setCursor(6, 36);  d.print(line1);
  d.setTextColor(C_FG, C_BG);
  d.setCursor(6, 52);  d.print(line2);
  d.setCursor(6, 90);  d.print("ENTER = confirm   ` = cancel");
  for (;;) {
    char k = readKey();
    if (k == '\r') return true;
    if (k == KEY_BACK) return false;
    delay(5);
  }
}

String textInput(const char* title, const String& initial, bool mask) {
  auto& d = M5Cardputer.Display;
  String val = initial;
  for (;;) {
    header(title);
    d.setTextColor(C_FG, C_BG);
    d.setCursor(6, 40);
    String shown;
    if (mask) { for (size_t i = 0; i < val.length(); ++i) shown += '*'; }
    else shown = val;
    d.print("> "); d.print(shown); d.print("_");
    d.setTextColor(C_DIM, C_BG);
    d.setCursor(6, SCR_H - 12);
    d.print("ENTER=ok  DEL=del  `=cancel");

    // readKey() maps DEL to Back; for text entry we need DEL to delete, so poll
    // the keyboard state directly here.
    M5Cardputer.update();
    if (M5Cardputer.Keyboard.isChange() && M5Cardputer.Keyboard.isPressed()) {
      auto st = M5Cardputer.Keyboard.keysState();
      if (st.enter) return val;
      if (st.del && val.length()) { val.remove(val.length() - 1); }
      else if (st.del) { /* empty: ignore */ }
      for (auto c : st.word) {
        if (c == KEY_BACK) return String();   // cancel
        val += c;
      }
    }
    delay(8);
  }
}

// ------------------------------- LogPane ------------------------------------
LogPane::LogPane(const String& title) : title_(title) { redraw(); }

void LogPane::push(const String& line) {
  lines_.push_back(line);
  if (lines_.size() > 9) lines_.erase(lines_.begin());
  redraw();
}

void LogPane::status(const String& s) { status_ = s; redraw(); }

void LogPane::progress(int done, int total, uint32_t startMs, const String& note) {
  pbDone_ = done; pbTotal_ = total;
  String s = note.length() ? (note + "  ") : String();
  s += String(done) + "/" + String(total);
  if (startMs && done > 0 && done < total) {
    uint32_t el  = millis() - startMs;
    uint32_t rem = (uint32_t)(((uint64_t)el * (total - done)) / done) / 1000u;  // sec
    char eta[16];
    snprintf(eta, sizeof(eta), "  ETA %lu:%02lu",
             (unsigned long)(rem / 60), (unsigned long)(rem % 60));
    s += eta;
  } else if (done >= total) {
    s += "  done";
  }
  status(s);   // redraw()s
}

void LogPane::redraw() {
  header(title_.c_str());
  auto& d = M5Cardputer.Display;
  d.setTextColor(C_FG, C_BG);
  for (size_t i = 0; i < lines_.size(); ++i) {
    d.setCursor(4, 18 + (int)i * 12);
    d.print(lines_[i]);
  }
  d.fillRect(0, SCR_H - 12, SCR_W, 12, C_DIM);
  d.setTextColor(C_BG, C_DIM);
  d.setCursor(4, SCR_H - 10);
  d.print(status_.length() ? status_ : String("`=back"));
  // 2px progress overlay on the top edge of the status bar
  if (pbTotal_ > 0) {
    int dn = pbDone_ < pbTotal_ ? pbDone_ : pbTotal_;
    int w  = SCR_W * dn / pbTotal_;
    d.fillRect(0, SCR_H - 12, w, 2, C_ACC);
  }
  d.setTextColor(C_FG, C_BG);
}

bool LogPane::pumpExit() { return readKey() == KEY_BACK; }

}  // namespace ui
