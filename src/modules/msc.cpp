// =============================================================================
//  msc.cpp - USB mass-storage exfil target (BadUSB/TinyUSB build only).
//  Presents a removable USB drive to the host, backed by a fixed-size image
//  file on the SD (/cardops/exfil.img), so no raw-SD block driver is needed.
//  Files the host drops land in the image; mount/extract it later on your box
//  (e.g. `mount -o loop exfil.img`). For AUTHORIZED assessments; gated.
//
//  First use: the host will offer to format the drive (the blank image isn't
//  pre-formatted) - that's expected. Size is CARDOPS_MSC_MB (default 16 MB).
// =============================================================================
#include "../config.h"

#ifdef CARDOPS_BADUSB

#include "modules.h"
#include "../ui.h"
#include "../sdlog.h"
#include <SD.h>
#include "USB.h"
#include "USBMSC.h"

#ifndef CARDOPS_MSC_MB
#define CARDOPS_MSC_MB 16
#endif
#define MSC_IMG  LOG_ROOT "/exfil.img"
#define MSC_BLK  512

namespace mod {

static USBMSC s_msc;
static File   s_img;
static bool   s_mscUp = false;

static int32_t mscRead(uint32_t lba, uint32_t offset, void* buffer, uint32_t bufsize) {
  if (!s_img) return -1;
  if (!s_img.seek((uint64_t)lba * MSC_BLK + offset)) return -1;
  return (int32_t)s_img.read((uint8_t*)buffer, bufsize);
}
static int32_t mscWrite(uint32_t lba, uint32_t offset, uint8_t* buffer, uint32_t bufsize) {
  if (!s_img) return -1;
  if (!s_img.seek((uint64_t)lba * MSC_BLK + offset)) return -1;
  int32_t w = (int32_t)s_img.write(buffer, bufsize);
  s_img.flush();
  return w;
}
static bool mscStartStop(uint8_t, bool, bool) { return true; }

// Ensure the backing image exists at the configured size.
static bool ensureImage(uint32_t bytes) {
  if (SD.exists(MSC_IMG)) {
    File f = SD.open(MSC_IMG, FILE_READ);
    if (f) { uint32_t sz = f.size(); f.close(); if (sz >= bytes) return true; }
  }
  File f = SD.open(MSC_IMG, FILE_WRITE);
  if (!f) return false;
  // extend to size by seeking past the end and writing one byte (FatFs zero-fills)
  if (!f.seek(bytes - 1)) { f.close(); return false; }
  f.write((uint8_t)0);
  f.close();
  return true;
}

void mscExfil() {
  if (!gFlags.allowActive) { ui::confirm("Blocked","Enable Active TX","in Settings (RoE)."); return; }
  if (!sdlog::begin()) { ui::toast("no SD (FAT32? System>remount)", 1600); return; }
  if (!ui::confirm("USB drive?", "exposes exfil.img", "authorized target only")) return;

  uint32_t bytes = (uint32_t)CARDOPS_MSC_MB * 1024UL * 1024UL;
  ui::toast("preparing image...", 400);
  if (!ensureImage(bytes)) { ui::toast("image fail", 1200); return; }
  s_img = SD.open(MSC_IMG, "r+");
  if (!s_img) { ui::toast("open fail", 1200); return; }

  if (!s_mscUp) {
    s_msc.vendorID("CardOps");
    s_msc.productID("Exfil");
    s_msc.productRevision("1.0");
    s_msc.onRead(mscRead);
    s_msc.onWrite(mscWrite);
    s_msc.onStartStop(mscStartStop);
    s_msc.mediaPresent(true);
    s_msc.begin(bytes / MSC_BLK, MSC_BLK);
    USB.begin();
    s_mscUp = true;
  }

  ui::LogPane pane("USB MSC exfil");
  pane.push("drive live (" + String(CARDOPS_MSC_MB) + "MB)");
  pane.push("host may offer to format");
  pane.push("files -> exfil.img");
  pane.status("`=back (stops drive)");
  while (!pane.pumpExit()) delay(50);

  s_msc.mediaPresent(false);
  s_img.flush(); s_img.close();
  ui::toast("drive stopped", 900);
}

}  // namespace mod

#else
#include "modules.h"
namespace mod { void mscExfil() {} }
#endif  // CARDOPS_BADUSB
