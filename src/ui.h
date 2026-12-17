// =============================================================================
//  ui.h - tiny scrolling list menu + helpers for the 240x135 display
// =============================================================================
#pragma once
#include <Arduino.h>
#include <functional>
#include <vector>

namespace ui {

void begin();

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
  bool pumpExit();                   // true when user pressed Back
 private:
  String title_;
  std::vector<String> lines_;
  String status_;
  void redraw();
};

}  // namespace ui
