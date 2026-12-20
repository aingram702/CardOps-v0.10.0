# Changelog

All notable changes to CardOps. Format loosely follows
[Keep a Changelog](https://keepachangelog.com/); versions are the firmware
`CARDOPS_VERSION` string.

## [0.10.0] — 2026-12-19
### Added — stealth blend-in profile (Samsung Android)
- New `netid` identity layer. In **stealth** mode the device presents the
  fingerprint of a Samsung Android phone to anyone watching the air/wire during
  an authorized engagement; in **bench** mode it uses its real identity.
  - **WiFi MAC** (STA, used for scans/probe-requests/joins) uses a real Samsung
    IEEE OUI. The MAC is a Samsung OUI + *this device's own* lower 3 bytes —
    a generic Samsung device, **not a clone of any specific handset** (so it
    can't be misattributed to a real person's phone). Installed via the base-MAC
    override at boot so every radio start inherits it.
  - **DHCP hostname** looks like a Galaxy handset (`Galaxy-S23` default,
    override with `stealth_host=` in `cardops.ini`).
  - **HTTP User-Agent** on outbound requests (HTTP fingerprint, default-cred
    check, portal clone) is a current Samsung-Chrome UA (Galaxy S23 / Android 14).
  - **Web console AP** advertises a phone-style SSID (`Galaxy-S23`) in stealth
    instead of `CardOps-Admin`.
  - Identity follows the theme and swaps live on toggle (`b` / Settings → Theme),
    applying at the next radio start. **System info** shows the active profile
    and the current MAC.
  - Scope: this only changes the device's **own** fingerprint to blend in — it
    does not impersonate a specific person/device or spoof a target's MAC.

## [0.9.1] — 2026-12-19
### Fixed — SD card not detected
- **Shared-bus contention**: the microSD shares the HSPI bus with the LoRa-1262 /
  CC1101 Cap. Mount now drives every chip-select on the bus (SD, LoRa NSS,
  CC1101 CS) HIGH before init, so a Cap device can't hold the bus and block the
  card from enumerating.
- **Clock fallback**: `sdlog::begin()` now tries 25 → 16 → 10 → 4 MHz (with a full
  `SD.end()` between attempts) instead of a single 25 MHz try. Longer Cap traces
  frequently won't train at 25 MHz, which looked like "no SD".
### Added
- **System info**: SD line now shows the live card descriptor (type / size /
  mount clock, e.g. `SDHC 29.7G @16M`), and **`r` re-mounts** the card on demand
  (for a card inserted after boot). Error toasts now point to it and flag FAT32.

## [0.9.0] — 2026-12-18
### Added
- **Web console** (System → Web console): the old SoftAP loot page is now a full
  remote dashboard served over the private WPA2 admin AP. Live auto-refreshing
  status (battery, SD free, loot count, GPS fix/sats, clock, uptime, AP clients,
  rails, theme, channel), a one-tap **passive WiFi scan** with results table,
  loot browse + download, session-summary viewer, `cardops.ini` editor, and
  **safe remote settings** (brightness, theme, JSON export, channel lock) plus
  **clock sync from the browser's time**.
  - Gated by a one-time **token shown on the device screen** (second factor over
    the AP password); the token is regenerated each time the console starts and
    cleared when it stops.
  - **Passive by design**: the console cannot remotely arm or fire anything that
    transmits or writes — no deauth, captive portal, LoRa/SubGHz TX, RFID/NFC
    writes or emulation, and no BadUSB. Those keep their on-device rails and
    physical confirm, so no bystander-affecting action can be triggered over the
    air.

## [0.8.0] — 2026-12-17
### Added — usability
- **Status-bar expansion**: header now shows SD free space (`…M`) and loot-file
  count (`L…`) alongside the G/A/P/S flags and battery; cached and suppressed
  during pcap capture so it never stalls a live sniff. Home screen title carries
  the engagement **operator tag** when set.
- **Progress + ETA** on long sweeps (port scan, host discovery, ARP, HTTP
  fingerprint, DNS reverse, banners): `done/total  ETA m:ss` plus a thin bar.
- **Timed capture** (WiFi menu): run Probe recon / Packet capture / Wardrive for
  a fixed 1–60 min then auto-stop and flush the summary — unattended drop-box use
  (passive only). Capture panes show a `t-NNs` countdown.
- **Unified loot browser**: folder title shows file count + total size; new
  **Rename** action for field tagging of captures.
- **Dedup counters** in packet capture: live unique **devices** (tx MAC) and
  **APs** (BSSID) tally, not just raw packet/drop counts.
- **CSV schema stamping**: every CardOps CSV gets a leading
  `#cardops schema=<name> v=1 fw=<ver> op=<op> ts=<stamp>` line; `cardops2report.py`
  skips it, so column layout + firmware version travel with each capture.
  (pcap and the WiGLE wardrive CSV keep their standard formats.)
- **NTP clock sync** when associated: clock auto-seeds over any joined WLAN
  (host discovery / port scan / TLS), plus an **NTP option** in Set clock. GPS no
  longer required for real timestamps on a network.
- **Theme / brightness quick-toggle**: `b` from any menu (and Settings → Theme)
  flips **bench** (bright white/green) ↔ **stealth** (dim red), persisted in NVS
  and settable via `theme=stealth` in `cardops.ini`.

## [0.7.0] — 2026-12-17
### Added — WiFi
- Deauth→handshake **auto-chain** (deauth until crackable, then stop).
- **Hidden-SSID reveal** from probe-response / (re)association frames.
- Captive-portal **page cloner** (`portalClone`) → `/cardops/portal/cloned.html`.
### Added — Network
- **ARP scan** (IP+MAC via lwip), **HTTP fingerprint** sweep, **TLS cert grabber**
  (mbedtls, isolated `CARDOPS_WITH_TLS`), **SNMP** community check, **default-cred**
  (HTTP Basic) check, **DNS reverse** PTR sweep.
### Added — RF / NFC
- **IR** transmit / TV-off sweep / record-replay (onboard LED, `CARDOPS_WITH_IR`).
- **CC1101 SubGHz** RSSI scan / RX / gated TX (`CARDOPS_WITH_CC1101`, needs cap wiring).
- **NTAG/Ultralight** read-all / write-page / PWD_AUTH (`CARDOPS_WITH_NTAG`).
- **NFC relay** store-and-replay (reduced scope; live relay needs two readers).
### Added — Platform
- **Web UI** over a WPA2 admin SoftAP: browse/download loot, edit `cardops.ini`.
- **Honeypot AP** logging associations (no creds).
- **Stealth / drop-box** mode (screen-dark capture).
### Changed
- `cardops2report.py`: **HTML** output, **pcap EAPOL/PMKID** parsing, **OUI** vendor
  enrichment (`--html`, `--oui`).

## [0.6.0] — 2026-12-17
### Added — WiFi/Network
- **Target hand-off** — set a target in Scan (`t`), reused by Handshake and
  Packet capture.
- **Assoc map** — passive client↔AP association mapping.
- **Handshake quality indicator** — tracks M1/M2 (ToDS/FromDS) + PMKID and writes
  a crackability verdict to a `.txt` sidecar.
- **Network recon** — subnet host discovery (ICMP), service banner grab,
  DHCP/gateway/DNS recon + captive-portal detection, mDNS/SSDP/NBNS enumeration.
### Added — RF / NFC / BLE / USB
- **LoRaWAN sniffer** (MHDR/DevAddr/FCnt field decode) and **Meshtastic** preset
  sniffer (SF11/BW250, sync 0x2B).
- **RFID UID/dump library** (`uid_library.csv`, replay-clone) and **Mifare key
  recovery** (dictionary recovery + per-sector key map + offline hand-off).
- **BLE suite** (NimBLE): device scanner, GATT enumeration, BLE-HID keyboard
  (gated, `CARDOPS_WITH_BLE_HID`).
- **Extended DuckyScript** (`KEYDELAY`, `DELAY_RANDOM`, `HOLD`/`RELEASE`) and
  **USB mass-storage exfil** target (FAT image on SD; badusb build).
### Added — workflow
- **Main-menu categories** (WiFi / Network / RF / NFC / BLE / USB / System).
- **GPS-tagging + ISO timestamps** across capture logs; GPS seeds a software
  **clock** (or set manually).
- **cardops.ini** runtime config (operator/engagement/rails/LoRa defaults).
- **Session summary** (`summary.txt`) + **JSON export** (`.jsonl` siblings).
- **Loot browser**: hex viewer + finding flags (`findings.txt`).
- **Low-battery** warning + auto-dim.
- **`tools/cardops2report.py`** — host-side SD → Markdown/JSON report.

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
