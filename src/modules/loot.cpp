// =============================================================================
//  loot.cpp - on-device SD browser for captured artifacts.
//  Browse /cardops, enter subfolders, view text/CSV captures, delete files.
//  Lets you confirm a capture in the field without pulling the card.
// =============================================================================
#include "modules.h"
#include "../ui.h"
#include "../sdlog.h"
#include "../config.h"
#include "../rtcclock.h"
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

// Hex viewer: 64 bytes/screen (8 rows of 8), scroll by page.
static void hexView(const String& path) {
  File f = SD.open(path, FILE_READ);
  if (!f) { ui::toast("open failed", 1000); return; }
  uint32_t size = f.size();
  auto& d = M5Cardputer.Display;
  uint32_t off = 0;
  String title = path.substring(path.lastIndexOf('/') + 1);
  for (;;) {
    ui::header(title.c_str());
    uint8_t buf[64];
    f.seek(off);
    int n = f.read(buf, 64);
    d.setTextColor(0xFFFF, 0x0000);
    for (int r = 0; r < 8 && r * 8 < n; ++r) {
      char line[48]; int p = 0;
      p += snprintf(line + p, sizeof(line) - p, "%04X ", (unsigned)(off + r * 8));
      for (int i = 0; i < 8; ++i) {
        int idx = r * 8 + i;
        if (idx < n) p += snprintf(line + p, sizeof(line) - p, "%02X", buf[idx]);
        else         p += snprintf(line + p, sizeof(line) - p, "  ");
        if (i == 3) p += snprintf(line + p, sizeof(line) - p, " ");
      }
      p += snprintf(line + p, sizeof(line) - p, " ");
      for (int i = 0; i < 8; ++i) {
        int idx = r * 8 + i;
        char c = (idx < n && buf[idx] >= 32 && buf[idx] < 127) ? (char)buf[idx] : (idx < n ? '.' : ' ');
        p += snprintf(line + p, sizeof(line) - p, "%c", c);
      }
      d.setCursor(2, 18 + r * 13);
      d.print(line);
    }
    d.fillRect(0, SCR_H - 12, SCR_W, 12, 0x8410);
    d.setTextColor(0x0000, 0x8410);
    d.setCursor(4, SCR_H - 10);
    d.print(String(off) + "/" + String(size) + "  ;/. page  `=back");
    d.setTextColor(0xFFFF, 0x0000);

    char k = 0; while (!(k = ui::readKey())) delay(5);
    if (k == KEY_BACK) { f.close(); return; }
    else if (k == KEY_DOWN && off + 64 < size) off += 64;
    else if (k == KEY_UP && off >= 64) off -= 64;
  }
}

// Flag a capture as a finding: append its path to /cardops/findings.txt.
static void flagFile(const String& path) {
  sdlog::appendLine(LOG_ROOT "/findings.txt", clk::stamp() + "," + path);
  ui::toast("flagged as finding", 900);
}

// Browse one directory; returns when the user backs out of it.
static void browse(const String& dirPath) {
  for (;;) {
    // (re)list directory each loop so deletes refresh
    std::vector<String> names;      // display labels
    std::vector<String> paths;      // full paths
    std::vector<bool>    isDir;
    uint32_t totBytes = 0; int fileN = 0;
    File dir = SD.open(dirPath);
    if (dir) {
      for (File e = dir.openNextFile(); e; e = dir.openNextFile()) {
        String full = e.path() ? String(e.path()) : (dirPath + "/" + e.name());
        String nm = full.substring(full.lastIndexOf('/') + 1);
        if (e.isDirectory()) { names.push_back("[" + nm + "]"); isDir.push_back(true); }
        else { names.push_back(nm + "  " + humanSize(e.size())); isDir.push_back(false);
               totBytes += e.size(); fileN++; }
        paths.push_back(full);
        e.close();
      }
      dir.close();
    }
    if (names.empty()) names.push_back("(empty)");

    // Title carries a quick roll-up of this folder (file count + total size).
    String folder = dirPath.substring(dirPath.lastIndexOf('/') + 1);
    if (folder.isEmpty()) folder = dirPath;
    String title = folder + " (" + String(fileN) + "/" + humanSize(totBytes) + ")";

    std::vector<String> menu = names; menu.push_back("Back");
    int sel = ui::menu(title.c_str(), menu);
    if (sel < 0 || sel >= (int)paths.size()) return;   // Back / placeholder

    if (isDir[sel]) { browse(paths[sel]); continue; }

    // file actions
    int a = ui::menu(names[sel].c_str(),
                     { "View text", "Hex view", "Flag finding", "Rename", "Delete", "Back" });
    if (a == 0) viewFile(paths[sel]);
    else if (a == 1) hexView(paths[sel]);
    else if (a == 2) flagFile(paths[sel]);
    else if (a == 3) {
      String cur = paths[sel].substring(paths[sel].lastIndexOf('/') + 1);
      String base = paths[sel].substring(0, paths[sel].lastIndexOf('/') + 1);
      String nn = ui::textInput("New name", cur);
      if (nn.length() && nn != cur) {
        if (SD.rename(paths[sel], base + nn)) ui::toast("renamed", 800);
        else ui::toast("rename failed", 1000);
      }
    }
    else if (a == 4) {
      if (ui::confirm("Delete file?", names[sel].c_str(), "cannot be undone")) {
        if (SD.remove(paths[sel])) ui::toast("deleted", 800);
        else ui::toast("delete failed", 1000);
      }
    }
  }
}

void loot() {
  if (!sdlog::begin()) { ui::confirm("No SD card", "Insert a FAT32 card;", "System > r=remount"); return; }
  if (!SD.exists(LOG_ROOT)) { ui::toast("no /cardops yet", 1000); return; }
  browse(LOG_ROOT);
}

}  // namespace mod
