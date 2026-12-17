// =============================================================================
//  ble_scan.cpp - BLE device scanner + GATT enumeration (NimBLE).
//  Passive/active scan of nearby BLE advertisers, and a connect-and-enumerate
//  GATT browser. On-chip radio; no extra hardware. Transmits only normal BLE
//  scan requests / a GATT connection to a device you select.
// =============================================================================
#include "../config.h"

#if CARDOPS_WITH_BLE

#include "modules.h"
#include "../ui.h"
#include "../sdlog.h"
#include "../rtcclock.h"
#include "../session.h"
#include <vector>
#include <NimBLEDevice.h>

namespace mod {

static String stdstr(const std::string& s) { return String(s.c_str()); }

void bleScan() {
  NimBLEDevice::init("");
  NimBLEScan* scan = NimBLEDevice::getScan();
  scan->setActiveScan(true);
  scan->setInterval(45);
  scan->setWindow(15);

  String path = sdlog::uniquePath("ble", "csv");
  String jpath = sdlog::jsonSibling(path);
  sdlog::appendLine(path, "time,addr,rssi,name,service");

  ui::LogPane pane("BLE scan");
  pane.push("scanning 6s...");
  NimBLEScanResults res = scan->start(6, false);
  int n = res.getCount();
  for (int i = 0; i < n; ++i) {
    NimBLEAdvertisedDevice d = res.getDevice(i);   // returned by value in NimBLE 1.4
    int rssi = d.getRSSI();
    String addr = stdstr(d.getAddress().toString());
    String name = d.haveName() ? stdstr(d.getName()) : String("");
    String svc  = d.haveServiceUUID() ? stdstr(d.getServiceUUID().toString()) : String("");
    sdlog::appendLine(path, clk::stamp() + "," + addr + "," + rssi + ",\"" +
                            name + "\",\"" + svc + "\"");
    if (gFlags.jsonExport)
      sdlog::appendLine(jpath, "{\"ts\":\"" + clk::stamp() + "\",\"addr\":\"" + addr +
        "\",\"rssi\":" + rssi + ",\"name\":\"" + sdlog::jesc(name) +
        "\",\"svc\":\"" + svc + "\"}");
    session::bump("ble_devices");
    pane.push(String(rssi) + " " + (name.length() ? name : addr));
  }
  pane.push("found " + String(n));
  scan->clearResults();
  NimBLEDevice::deinit(true);
  pane.status("ble.csv saved  `=back");
  while (!pane.pumpExit()) delay(20);
}

void bleGatt() {
  NimBLEDevice::init("");
  NimBLEScan* scan = NimBLEDevice::getScan();
  scan->setActiveScan(true);
  ui::toast("scanning 5s...", 300);
  NimBLEScanResults res = scan->start(5, false);
  int n = res.getCount();
  if (n == 0) { NimBLEDevice::deinit(true); ui::toast("no devices", 1000); return; }

  std::vector<NimBLEAddress> addrs;
  std::vector<String> labels;
  for (int i = 0; i < n; ++i) {
    NimBLEAdvertisedDevice d = res.getDevice(i);
    addrs.push_back(d.getAddress());
    String name = d.haveName() ? stdstr(d.getName()) : stdstr(d.getAddress().toString());
    labels.push_back(String(d.getRSSI()) + " " + name);
  }
  scan->clearResults();

  std::vector<String> menu = labels; menu.push_back("Back");
  int sel = ui::menu("GATT: pick device", menu);
  if (sel < 0 || sel >= (int)addrs.size()) { NimBLEDevice::deinit(true); return; }

  ui::LogPane pane("GATT enum");
  pane.push("connecting...");
  NimBLEClient* c = NimBLEDevice::createClient();
  if (!c->connect(addrs[sel])) {
    pane.push("connect failed");
    NimBLEDevice::deleteClient(c); NimBLEDevice::deinit(true);
    while (!pane.pumpExit()) delay(20);
    return;
  }
  String path = sdlog::uniquePath("gatt", "csv");
  sdlog::appendLine(path, "service,characteristic,props");

  std::vector<NimBLERemoteService*>* svcs = c->getServices(true);
  for (auto* svc : *svcs) {
    String su = stdstr(svc->getUUID().toString());
    pane.push("svc " + su.substring(0, 18));
    std::vector<NimBLERemoteCharacteristic*>* chars = svc->getCharacteristics(true);
    for (auto* ch : *chars) {
      String flags;
      if (ch->canRead())   flags += "R";
      if (ch->canWrite())  flags += "W";
      if (ch->canNotify()) flags += "N";
      if (ch->canIndicate()) flags += "I";
      sdlog::appendLine(path, su + "," + stdstr(ch->getUUID().toString()) + "," + flags);
    }
  }
  session::bump("gatt_enum");
  c->disconnect();
  NimBLEDevice::deleteClient(c);
  NimBLEDevice::deinit(true);
  pane.push("saved gatt.csv");
  while (!pane.pumpExit()) delay(20);
}

}  // namespace mod

#else  // BLE disabled
#include "modules.h"
namespace mod { void bleScan() {} void bleGatt() {} }
#endif  // CARDOPS_WITH_BLE
