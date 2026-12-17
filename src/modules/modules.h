// =============================================================================
//  modules.h - entry points for every assessment module. Each runs its own
//  interactive loop and returns when the operator presses Back.
// =============================================================================
#pragma once

namespace mod {

void wifiScan();        // passive AP enumeration -> CSV
void wifiRecon();       // promiscuous probe/station sniffer -> CSV (presence)
void wardrive();        // AP scan + optional GPS -> wigle-style CSV
void handshakeCapture();// PMKID/EAPOL capture (passive + optional deauth) -> pcap
void evilPortal();      // authorized captive-portal credential capture
void portScan();        // TCP connect scan of a host on the joined network
void rfidNfc();         // RFID2 (WS1850S) + NFC Universal Unit (ST25R3916)
void loraRecon();       // SX1262 LoRa sweep / sniffer / (gated) TX test
void wids();            // passive deauth/disassoc flood detector
void pktMon();          // general 802.11 capture to pcap on a locked channel
void badusb();          // DuckyScript HID injection (only in the BadUSB build)
void loot();            // SD capture browser (view / delete)
void settings();        // toggle engagement rails, channel lock, etc.
void sysInfo();         // board / radio / SD status

}  // namespace mod
