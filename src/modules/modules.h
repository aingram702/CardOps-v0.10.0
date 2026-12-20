// =============================================================================
//  modules.h - entry points for every assessment module. Each runs its own
//  interactive loop and returns when the operator presses Back.
// =============================================================================
#pragma once

namespace mod {

// --- WiFi ---
void wifiScan();        // passive AP enumeration -> CSV
void wifiRecon();       // promiscuous probe/station sniffer -> CSV (presence)
void wardrive();        // AP scan + optional GPS -> wigle-style CSV
void handshakeCapture();// PMKID/EAPOL capture + crackability indicator -> pcap
void pktMon();          // general 802.11 capture to pcap on a locked channel
void wids();            // passive deauth/disassoc flood detector
void assocMap();        // client <-> AP association map
void hiddenReveal();    // recover cloaked SSIDs from mgmt frames
void timedCapture();    // run a passive capture for a fixed duration (drop-box)
void portalClone();     // scrape a real web/portal page to SD for the portal

// --- Network (post-join) ---
void hostDiscovery();   // subnet host sweep
void arpScan();         // ARP sweep -> IP + MAC (vendor)
void portScan();        // TCP connect scan of a host
void serviceBanners();  // grab banners on open ports
void httpFinger();      // HTTP status/server/title sweep
void tlsGrab();         // TLS certificate inventory
void snmpCheck();       // SNMP community string check
void defaultCreds();    // HTTP Basic default-credential check
void dhcpRecon();       // gateway / DNS / lease / captive info
void dnsRecon();        // reverse PTR lookups + AXFR attempt
void mdnsEnum();        // mDNS + SSDP + NBNS discovery

// --- RF / Sub-GHz ---
void loraRecon();       // SX1262 sweep / sniffer / (gated) TX test
void loraWan();         // LoRaWAN PHY sniffer + field decode
void meshSniff();       // Meshtastic preset RX presence/header view
void irMenu();          // IR transmit / record-replay (onboard LED)
void cc1101Menu();      // CC1101 SubGHz (cap)

// --- NFC / RFID ---
void rfidNfc();         // RFID2 (WS1850S) + NFC Universal Unit (ST25R3916)
void mifareRecover();   // nonce capture + mfkey32-style key recovery
void nfcRelay();        // store-and-replay capture workflow

// --- Bluetooth LE (NimBLE) ---
void bleScan();         // BLE device scanner
void bleGatt();         // GATT service/characteristic enumeration
void bleHid();          // BLE-HID wireless keystroke injection (gated)

// --- USB / HID (BadUSB build only) ---
void badusb();          // DuckyScript HID injection from SD
void mscExfil();        // USB mass-storage exfil target (gated)

// --- System ---
void loot();            // SD capture browser (view / hex / delete / flag)
void evilPortal();      // authorized captive-portal credential capture
void honeypot();        // open AP that logs associations (no creds)
void webUi();           // SoftAP remote console: status, scan, loot, safe settings
void stealthMode();     // screen-off drop-box capture
void settings();        // toggle engagement rails, channel lock, etc.
void setClock();        // manual UTC clock set
void sysInfo();         // board / radio / SD status

}  // namespace mod
