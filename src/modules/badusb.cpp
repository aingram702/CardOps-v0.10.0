// =============================================================================
//  badusb.cpp - USB-HID keystroke injection (DuckyScript subset) from SD.
//
//  Reads a payload from /cardops/payloads/*.txt and types it into whatever host
//  the Cardputer is plugged into, as a USB keyboard. For AUTHORIZED physical
//  access assessments (unlocked-workstation / "evil maid" testing) within scope.
//
//  *** BUILD NOTE ***  HID needs the TinyUSB stack, so this module ONLY compiles
//  in the `cardputer_adv_badusb` environment (ARDUINO_USB_MODE=0 and
//  -DCARDOPS_BADUSB). The normal build leaves it out entirely and badusb() is a
//  no-op stub (see bottom), so the serial/USB-CDC workflow of the main firmware
//  is untouched.
//
//  Supported DuckyScript: REM, DELAY, DEFAULTDELAY/DEFAULT_DELAY, STRING,
//  STRINGLN, REPEAT, ENTER, GUI/WINDOWS, CTRL/CONTROL, ALT, SHIFT, TAB, ESC,
//  SPACE, DELETE, BACKSPACE, CAPSLOCK, UP/DOWN/LEFT/RIGHT, PAGEUP/PAGEDOWN,
//  HOME, END, INSERT, F1..F12, and modifier combos (e.g. "GUI r", "CTRL ALT DEL").
// =============================================================================
#include "../config.h"

#ifdef CARDOPS_BADUSB

#include "modules.h"
#include "../ui.h"
#include "../sdlog.h"
#include <SD.h>
#include <esp_random.h>
#include "USB.h"
#include "USBHIDKeyboard.h"

namespace mod {

static USBHIDKeyboard Keyboard;
static bool s_usbUp = false;
#define PAYLOAD_DIR  LOG_ROOT "/payloads"

// token -> HID keycode; returns 0 if the token is a single literal char.
static uint8_t keyFor(const String& t) {
  String u = t; u.toUpperCase();
  if (u == "ENTER" || u == "RETURN") return KEY_RETURN;
  if (u == "GUI"   || u == "WINDOWS" || u == "WIN") return KEY_LEFT_GUI;
  if (u == "CTRL"  || u == "CONTROL") return KEY_LEFT_CTRL;
  if (u == "ALT")   return KEY_LEFT_ALT;
  if (u == "SHIFT") return KEY_LEFT_SHIFT;
  if (u == "TAB")   return KEY_TAB;
  if (u == "ESC" || u == "ESCAPE") return KEY_ESC;
  if (u == "SPACE") return ' ';
  if (u == "DELETE" || u == "DEL") return KEY_DELETE;
  if (u == "BACKSPACE") return KEY_BACKSPACE;
  if (u == "CAPSLOCK")  return KEY_CAPS_LOCK;
  if (u == "UP"    || u == "UPARROW")    return KEY_UP_ARROW;
  if (u == "DOWN"  || u == "DOWNARROW")  return KEY_DOWN_ARROW;
  if (u == "LEFT"  || u == "LEFTARROW")  return KEY_LEFT_ARROW;
  if (u == "RIGHT" || u == "RIGHTARROW") return KEY_RIGHT_ARROW;
  if (u == "PAGEUP")   return KEY_PAGE_UP;
  if (u == "PAGEDOWN") return KEY_PAGE_DOWN;
  if (u == "HOME") return KEY_HOME;
  if (u == "END")  return KEY_END;
  if (u == "INSERT") return KEY_INSERT;
  if (u.length() >= 2 && u[0] == 'F') {            // F1..F12
    int n = u.substring(1).toInt();
    if (n >= 1 && n <= 12) return KEY_F1 + (n - 1);
  }
  if (t.length() == 1) return (uint8_t)t[0];        // literal char
  return 0;
}

// Press a line of tokens together as a chord (modifiers + final key), release.
static void pressCombo(const String& line) {
  int start = 0;
  while (start < (int)line.length()) {
    int sp = line.indexOf(' ', start);
    String tok = (sp < 0) ? line.substring(start) : line.substring(start, sp);
    tok.trim();
    if (tok.length()) {
      uint8_t k = keyFor(tok);
      if (k) Keyboard.press(k);
      else if (tok.length() == 1) Keyboard.press((uint8_t)tok[0]);
    }
    if (sp < 0) break;
    start = sp + 1;
  }
  delay(8);
  Keyboard.releaseAll();
}

static void runPayload(const String& path) {
  File f = SD.open(path, FILE_READ);
  if (!f) { ui::toast("open failed", 1000); return; }

  ui::LogPane pane("Running payload");
  pane.push(path.substring(path.lastIndexOf('/') + 1));
  uint32_t defDelay = 0;
  uint32_t keyDelay = 0;   // per-character delay for STRING (0 = fast print)
  String lastCmd;          // for REPEAT

  auto typeStr = [&](const String& s) {
    if (keyDelay == 0) { Keyboard.print(s); return; }
    for (size_t i = 0; i < s.length(); ++i) { Keyboard.print(s[i]); delay(keyDelay); }
  };

  auto exec = [&](String line) {
    line.trim();
    if (!line.length() || line.startsWith("REM")) return;
    int sp = line.indexOf(' ');
    String cmd = (sp < 0) ? line : line.substring(0, sp);
    String arg = (sp < 0) ? ""   : line.substring(sp + 1);
    String CU = cmd; CU.toUpperCase();

    if (CU == "DELAY")                        { delay((uint32_t)arg.toInt()); }
    else if (CU == "DEFAULTDELAY" || CU == "DEFAULT_DELAY") { defDelay = arg.toInt(); }
    else if (CU == "KEYDELAY" || CU == "STRING_DELAY")      { keyDelay = arg.toInt(); }
    else if (CU == "DELAY_RANDOM") {               // DELAY_RANDOM min max
      int s2 = arg.indexOf(' ');
      long lo = arg.substring(0, s2 < 0 ? arg.length() : s2).toInt();
      long hi = s2 < 0 ? lo : arg.substring(s2 + 1).toInt();
      if (hi < lo) hi = lo;
      delay(lo + (esp_random() % (uint32_t)(hi - lo + 1)));
    }
    else if (CU == "STRING")                  { typeStr(arg); }
    else if (CU == "STRINGLN")                { typeStr(arg); Keyboard.write(KEY_RETURN); }
    else if (CU == "HOLD") {                   // press modifiers/keys, no release
      int st = 0;
      while (st < (int)arg.length()) {
        int s2 = arg.indexOf(' ', st);
        String tok = (s2 < 0) ? arg.substring(st) : arg.substring(st, s2);
        tok.trim();
        if (tok.length()) { uint8_t k = keyFor(tok); if (!k && tok.length() == 1) k = (uint8_t)tok[0]; if (k) Keyboard.press(k); }
        if (s2 < 0) break; st = s2 + 1;
      }
    }
    else if (CU == "RELEASE")                 { Keyboard.releaseAll(); }
    else                                      { pressCombo(line); }
    if (defDelay) delay(defDelay);
  };

  while (f.available()) {
    String line = f.readStringUntil('\n');
    line.replace("\r", "");
    String CU = line; CU.trim(); CU.toUpperCase();
    if (CU.startsWith("REPEAT")) {
      int n = CU.substring(6).toInt();
      for (int i = 0; i < n; ++i) exec(lastCmd);
    } else {
      exec(line);
      if (line.length() && !CU.startsWith("REM")) lastCmd = line;
    }
    if (ui::readKey() == KEY_BACK) { pane.push("ABORTED"); break; }
  }
  f.close();
  pane.push("done");
  while (!pane.pumpExit()) delay(20);
}

void badusb() {
  if (!s_usbUp) {
    Keyboard.begin();
    USB.begin();
    s_usbUp = true;
    delay(400);   // let the host enumerate the keyboard
  }

  if (!sdlog::begin()) { ui::confirm("No SD","payloads live on","/cardops/payloads/"); return; }
  if (!SD.exists(PAYLOAD_DIR)) SD.mkdir(PAYLOAD_DIR);

  // list *.txt payloads
  std::vector<String> names;
  File dir = SD.open(PAYLOAD_DIR);
  if (dir) {
    for (File e = dir.openNextFile(); e; e = dir.openNextFile()) {
      String n = e.name();
      if (n.endsWith(".txt") || n.endsWith(".TXT")) names.push_back(n.substring(n.lastIndexOf('/') + 1));
      e.close();
    }
    dir.close();
  }
  if (names.empty()) { ui::confirm("No payloads", "drop .txt files in", "/cardops/payloads/"); return; }

  for (;;) {
    int s = ui::menu("BadUSB payloads", [&]{
      std::vector<String> m = names; m.push_back("Back"); return m; }());
    if (s < 0 || s >= (int)names.size()) return;
    if (ui::confirm("Inject keystrokes?", names[s].c_str(), "authorized target only"))
      runPayload(String(PAYLOAD_DIR) + "/" + names[s]);
  }
}

}  // namespace mod

#else  // ---- normal build: BadUSB not compiled in ----
#include "modules.h"
namespace mod { void badusb() {} }   // stub; menu entry is hidden anyway
#endif  // CARDOPS_BADUSB
