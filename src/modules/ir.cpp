// =============================================================================
//  ir.cpp - IR transmit (+ optional record/replay) using the Cardputer's
//  onboard IR LED. Send a manual NEC code, run a "TV-off" power sweep, or (if
//  an IR receiver is wired to IR_RX_PIN) record and replay a remote code.
//  Useful for facility assessments (projectors/AV/AC). Build: CARDOPS_WITH_IR.
// =============================================================================
#include "../config.h"

#if CARDOPS_WITH_IR

#include "modules.h"
#include "../ui.h"
#include "../sdlog.h"
#include "../rtcclock.h"
#include "../session.h"
#include <IRremoteESP8266.h>
#include <IRsend.h>
#if IR_RX_PIN >= 0
#include <IRrecv.h>
#include <IRutils.h>
#endif

namespace mod {

static IRsend s_irsend(IR_TX_PIN);

// A few common NEC "power" codes for a quick TV-off sweep (extend as needed).
static const uint64_t kPowerNEC[] = {
  0x20DF10EF, 0x04FB08F7, 0xE0E040BF, 0x2FD48B7, 0x10EF, 0x807F02FD, 0xA55A38C7 };
static const int kPowerN = sizeof(kPowerNEC) / sizeof(kPowerNEC[0]);

static void sendManual() {
  String h = ui::textInput("NEC code hex", "20DF10EF");
  if (h.isEmpty()) return;
  uint64_t code = strtoull(h.c_str(), nullptr, 16);
  s_irsend.sendNEC(code, 32);
  sdlog::appendLine(sdlog::uniquePath("ir", "csv"), clk::stamp() + ",NEC," + h);
  session::bump("ir_tx");
  ui::toast("sent NEC", 800);
}

static void tvOff() {
  ui::LogPane pane("IR TV-off sweep");
  for (int i = 0; i < kPowerN; ++i) {
    if (pane.pumpExit()) break;
    s_irsend.sendNEC(kPowerNEC[i], 32);
    pane.push("sent #" + String(i + 1));
    delay(120);
  }
  session::bump("ir_tx");
  pane.push("done");
  while (!pane.pumpExit()) delay(20);
}

#if IR_RX_PIN >= 0
static IRrecv s_irrecv(IR_RX_PIN);
static decode_results s_res;
static uint64_t s_last = 0; static int s_lastBits = 0;

static void recordReplay() {
  s_irrecv.enableIRIn();
  ui::LogPane pane("IR record");
  pane.push("point remote, press key");
  pane.push("r=replay last  `=back");
  for (;;) {
    char k = ui::readKey();
    if (k == KEY_BACK) break;
    if (k == 'r' && s_last) { s_irsend.sendNEC(s_last, s_lastBits ? s_lastBits : 32); pane.push("replayed"); }
    if (s_irrecv.decode(&s_res)) {
      s_last = s_res.value; s_lastBits = s_res.bits;
      String hx = uint64ToString(s_res.value, 16);
      sdlog::appendLine(sdlog::uniquePath("ir", "csv"), clk::stamp() + ",rx," + hx);
      session::bump("ir_rx");
      pane.push("got " + hx);
      s_irrecv.resume();
    }
    delay(10);
  }
}
#endif

void irMenu() {
  s_irsend.begin();
  for (;;) {
    int s = ui::menu("IR (onboard LED)", {
      "Send NEC code", "TV-off sweep",
#if IR_RX_PIN >= 0
      "Record / replay",
#else
      "Record (no RX wired)",
#endif
      "Back" });
    if (s == 0) sendManual();
    else if (s == 1) tvOff();
#if IR_RX_PIN >= 0
    else if (s == 2) recordReplay();
#else
    else if (s == 2) ui::confirm("No IR receiver", "set IR_RX_PIN in", "config.h to record");
#endif
    else return;
  }
}

}  // namespace mod

#else
#include "modules.h"
#include "../ui.h"
namespace mod { void irMenu() { ui::toast("IR disabled in build", 1000); } }
#endif  // CARDOPS_WITH_IR
