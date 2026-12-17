# Changelog

All notable changes to CardOps. Format loosely follows
[Keep a Changelog](https://keepachangelog.com/); versions are the firmware
`CARDOPS_VERSION` string.

## [0.5.0] — 2026-12-17
### Added
- **Loot browser** — on-device SD browser: enter folders, view CSV/text captures
  in a scrolling pager, delete files.
- **Packet capture** — general 802.11 capture (all frame types) on a locked
  channel to a Wireshark-readable `capture_*.pcap`.
- **Shared GPS** (`gps.*`) — single GNSS reader for the Cap LoRa-1262; wardrive
  and WiFi scans are GPS-tagged; `G` flag in the status bar on fix.
- **WiFi scan** — sort by RSSI, evil-twin flag (`!`), per-AP detail view with
  optional OUI vendor lookup (`/cardops/oui.txt`).
- **Captive portal** — operator pretext pages from `/cardops/portal/*.html`.
### Changed
- Status-bar battery read is cached (was re-reading the ADC every redraw).
- Fixed wardrive GPS to a single UART1 owner (was a duplicate `HardwareSerial`).

## [0.4.0] — 2026-12-17
### Added
- Persistent settings in NVS (rails, channel lock, brightness).
- Status bar (battery %, SD/rail flags) and brightness control.
- RFID: SD key dictionary (`/cardops/keys.txt`) + full 1K card clone.
- **WIDS** — passive deauth/disassoc flood detector.
- **BadUSB (HID)** — DuckyScript runner, in the opt-in `cardputer_adv_badusb`
  build (TinyUSB).

## [0.3.0] — 2026-12-16
### Added
- Peripheral modules: Unit RFID2 (WS1850S), NFC Universal Unit (ST25R3916,
  opt-in), Cap LoRa-1262 (SX1262) sweep/sniff/TX.
### Fixed
- Board target set to `esp32-s3-devkitc-1` (no PSRAM) — fixes the Stamp-S3A
  boot-loop (`rst:0x7 TG0WDT_SYS_RST`).
- Library versions aligned (M5Unified ≥ 0.2.8, M5GFX ≥ 0.2.11).
- Dependency sources corrected to live repos (kkloesener/MFRC522_I2C).

## [0.2.0] — 2026-12-16
### Added
- Core firmware: menu UI, SD logging, WiFi scan, probe recon, wardrive,
  handshake capture, port scan, captive portal, settings, sysinfo.
