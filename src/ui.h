// =============================================================================
//  ui.h - tiny scrolling list menu + helpers for the 240x135 display
// =============================================================================
#pragma once
#include <Arduino.h>
#include <functional>
#include <vector>

namespace ui {

void begin();

// ---- display theme (bench = bright white/green, stealth = dim red) ----------
// applyTheme() reads gFlags.theme and sets the palette + backlight.
void applyTheme();
void cycleTheme();          // flip bench<->stealth and apply (does not persist)
int  theme();               // 0 = bench, 1 = stealth

// Poll keyboard; returns one of KEY_UP/DOWN/LEFT/RIGHT/BACK, '\r' (enter),
// a printable char, or 0 if nothing new this frame.
char readKey();

// Blocking scrolling menu. Returns selected index, or -1 if Back pressed.
int menu(const char* title, const std::vector<String>& items, int start = 0);

// Full-screen status helpers used by the modules.
void header(const char* title);
void toast(const char* msg, uint16_t ms = 900);
bool confirm(const char* title, const char* line1, const char* line2 = "");

// On-device text entry using the Cardputer keyboard. Enter=accept, `=cancel
// (returns empty). If mask=true the value is shown as dots (passwords).
String textInput(const char* title, const String& initial = "", bool mask = false);

// Scrolling live log pane (modules push lines; Back exits the pane).
class LogPane {
 public:
  explicit LogPane(const String& title);
  void push(const String& line);
  void status(const String& s);     // single pinned bottom status line
  // Progress + ETA for long sweeps: sets the status line to
  // "<note>  done/total  ETA m:ss" and draws a thin progress bar. startMs is
  // the millis() captured before the loop (0 = no ETA).
  void progress(int done, int total, uint32_t startMs, const String& note = "");
  bool pumpExit();                   // true when user pressed Back
 private:
  String title_;
  std::vector<String> lines_;
  String status_;
  int pbDone_ = 0, pbTotal_ = 0;     // progress bar state (0 total = hidden)
  void redraw();
};

}  // namespace ui
