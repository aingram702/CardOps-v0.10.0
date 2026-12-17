// =============================================================================
//  loot.cpp - on-device SD browser for captured artifacts.
//  Browse /cardops, enter subfolders, view text/CSV captures, delete files.
//  Lets you confirm a capture in the field without pulling the card.
// =============================================================================
#include "modules.h"
#include "../ui.h"
#include "../sdlog.h"
#include "../config.h"
#include <SD.h>
#include <M5Cardputer.h>

namespace mod {

static String humanSize(uint32_t b) {
  if (b < 1024) return String(b) + "B";
  if (b < 1024UL * 1024) return String(b / 1024.0, 1) + "K";
  return String(b / (1024.0 * 1024), 1) + "M";
}

// Simple scrolling text viewer (first ~1000 lines of a file).
static void viewFile(const String& path) {
  File f = SD.open(path, FILE_READ);
  if (!f) { ui::toast("open failed", 1000); return; }
  std::vector<String> lines;
  while (f.available() && lines.size() < 1000) {
    String l = f.readStringUntil('\n'); l.replace("\r", "");
    lines.push_back(l);
  }
  f.close();
  if (lines.empty()) lines.push_back("(empty)");

  auto& d = M5Cardputer.Display;
  const int rows = 8;
  int top = 0;
  String title = path.substring(path.lastIndexOf('/') + 1);
  for (;;) {
    ui::header(title.c_str());
    d.setTextColor(0xFFFF, 0x0000);
    for (int i = 0; i < rows && top + i < (int)lines.size(); ++i) {
      d.setCursor(2, 18 + i * 13);
      d.print(lines[top + i].substring(0, 39));   // clip to width
    }
    d.fillRect(0, SCR_H - 12, SCR_W, 12, 0x8410);
    d.setTextColor(0x0000, 0x8410);
    d.setCursor(4, SCR_H - 10);
    d.print(String(top + 1) + "/" + (int)lines.size() + "  ;/. scroll  `=back");
    d.setTextColor(0xFFFF, 0x0000);

    char k = 0; while (!(k = ui::readKey())) delay(5);
    if (k == KEY_BACK) return;
    else if (k == KEY_UP)   top = max(0, top - rows);
    else if (k == KEY_DOWN) top = min((int)lines.size() - 1, top + rows);
  }
}

// Browse one directory; returns when the user backs out of it.
static void browse(const String& dirPath) {
  for (;;) {
    // (re)list directory each loop so deletes refresh
    std::vector<String> names;      // display labels
    std::vector<String> paths;      // full paths
    std::vector<bool>    isDir;
    File dir = SD.open(dirPath);
    if (dir) {
      for (File e = dir.openNextFile(); e; e = dir.openNextFile()) {
        String full = e.path() ? String(e.path()) : (dirPath + "/" + e.name());
        String nm = full.substring(full.lastIndexOf('/') + 1);
        if (e.isDirectory()) { names.push_back("[" + nm + "]"); isDir.push_back(true); }
        else { names.push_back(nm + "  " + humanSize(e.size())); isDir.push_back(false); }
        paths.push_back(full);
        e.close();
      }
      dir.close();
    }
    if (names.empty()) names.push_back("(empty)");

    std::vector<String> menu = names; menu.push_back("Back");
    int sel = ui::menu(dirPath.c_str(), menu);
    if (sel < 0 || sel >= (int)paths.size()) return;   // Back / placeholder

    if (isDir[sel]) { browse(paths[sel]); continue; }

    // file actions
    int a = ui::menu(names[sel].c_str(), { "View", "Delete", "Back" });
    if (a == 0) viewFile(paths[sel]);
    else if (a == 1) {
      if (ui::confirm("Delete file?", names[sel].c_str(), "cannot be undone")) {
        if (SD.remove(paths[sel])) ui::toast("deleted", 800);
        else ui::toast("delete failed", 1000);
      }
    }
  }
}

void loot() {
  if (!sdlog::begin()) { ui::confirm("No SD", "insert a card to", "browse captures"); return; }
  if (!SD.exists(LOG_ROOT)) { ui::toast("no /cardops yet", 1000); return; }
  browse(LOG_ROOT);
}

}  // namespace mod
