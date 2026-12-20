<div align="center">

# CardOps — User Manual

**Full install, flashing, hardware, and per-module guide for the CardOps
assessment firmware on the M5Stack Cardputer-Adv.**

![version](https://img.shields.io/badge/firmware-v0.10.0-19c37d)
![platform](https://img.shields.io/badge/MCU-ESP32--S3-informational)
![framework](https://img.shields.io/badge/build-PlatformIO%20%2F%20Arduino-orange)
![license](https://img.shields.io/badge/license-MIT-blue)

</div>

> **⚠️ Authorized use only.** Everything here assumes you are operating under a
> signed rules-of-engagement (RoE) document or on systems you own. Read
> [§8 Engagement rails & safety](#8-engagement-rails--safety) before using any
> feature that transmits or modifies. CardOps omits bystander-harassment
> features by design, and its stealth profile only changes the device's **own**
> fingerprint — it never clones or impersonates a specific person's device.

---

## Contents

1. [Overview](#1-overview)
2. [Hardware & pin map](#2-hardware--pin-map)
3. [Software prerequisites](#3-software-prerequisites)
4. [Get the code](#4-get-the-code)
5. [Build](#5-build)
6. [Flashing & troubleshooting](#6-flashing--troubleshooting)
7. [First boot & the UI](#7-first-boot--the-ui)
8. [Engagement rails & safety](#8-engagement-rails--safety)
9. [SD card: config & output files](#9-sd-card-config--output-files)
10. [Module reference](#10-module-reference)
11. [Web console (remote)](#11-web-console-remote)
12. [Stealth profile](#12-stealth-profile)
13. [BadUSB & DuckyScript](#13-badusb--duckyscript)
14. [Companion report tool](#14-companion-report-tool)
15. [Extending CardOps](#15-extending-cardops)
16. [Known limitations](#16-known-limitations)

---

## 1. Overview

CardOps is a single-binary, menu-driven firmware that covers the WiFi recon /
WPA audit / social-engineering / RFID-NFC / LoRa workflow you actually use on an
engagement. All capture output is written to microSD. Features that transmit or
modify (deauth, rogue AP, card writes, HID injection) are **disabled by default**
and gated behind on-device confirmations.

**Boot sequence** — configuration loads, the network identity is installed
*before* any radio starts, then the UI comes up:

```mermaid
flowchart LR
    A["prefs::load()<br/>NVS settings"] --> B["appcfg::load()<br/>/cardops/cardops.ini"]
    B --> C["netid::begin()<br/>identity / stealth profile"]
    C --> D["ui::begin()<br/>theme + display"]
    D --> E["sdlog::begin()<br/>mount microSD"]
    E --> F["session::begin()<br/>write engagement stamp"]
    F --> G["Main menu"]
```

**At a glance** — seven menu categories feed capture files to the SD, which a
host-side tool turns into a report:

```mermaid
flowchart LR
    subgraph DEV["CardOps device"]
      M["Modules<br/>(WiFi · Net · RF · NFC · BLE · USB · System)"]
    end
    M -->|"CSV / pcap / txt<br/>(schema-stamped)"| SD[("microSD<br/>/cardops/")]
    SD -->|"pull card"| PC["Host"]
    SD -.->|"Web console<br/>download"| PC
    PC --> R["cardops2report.py"]
    R --> OUT["report.md / .html / .json"]
```

---

## 2. Hardware & pin map

| Component | Detail |
|-----------|--------|
| Host | Cardputer-Adv — Stamp-S3A (ESP32-S3FN8, 8 MB flash, **no PSRAM**), ST7789V2 240×135, 56-key keyboard, microSD, onboard IR LED |
| RFID2 Unit | WS1850S, I²C `0x28`, 13.56 MHz, ISO14443A/B |
| NFC Universal Unit | ST25R3916, I²C `0x50`, reader + emulation *(opt-in)* |
| Cap LoRa-1262 | SX1262 (868–923 MHz) + GNSS |

**Pin map (set in `src/config.h`):**

| Bus | Pins |
|-----|------|
| microSD (HSPI) | SCK 40, MISO 39, MOSI 14, CS 12 |
| Port-A I²C (RFID2 / NFC) | SDA 2, SCL 1 |
| LoRa SX1262 (shares HSPI) | NSS 5, SCK 40, MISO 39, MOSI 14, IRQ/DIO1 4, RST 3, BUSY 6 |
| LoRa antenna switch (PI4IOE5V6408, Wire1) | SDA 8, SCL 9, addr `0x43` |
| LoRa GNSS (UART1) | RX 15, TX 13 |
| IR | TX 44 (onboard LED); RX unset (`-1`) |
| CC1101 (optional, shares HSPI) | CS 5, GDO0 4, GDO2 6 |

**Bus sharing** — the microSD and the LoRa/CC1101 Cap live on the *same* HSPI
bus with different chip-selects. CardOps uses one shared `SPIClass`:

```mermaid
flowchart TD
    S3["ESP32-S3"]
    S3 --> HSPI["HSPI bus<br/>SCK 40 · MISO 39 · MOSI 14"]
    HSPI -->|"CS 12"| SD[("microSD")]
    HSPI -->|"NSS 5"| LORA["LoRa SX1262"]
    HSPI -->|"CS 5"| CC["CC1101 (optional)"]
    S3 --> I2CA["Port-A I²C<br/>SDA 2 · SCL 1"]
    I2CA -->|"0x28"| RFID["RFID2 WS1850S"]
    I2CA -->|"0x50"| NFC["NFC ST25R3916"]
    S3 --> W1["Wire1<br/>SDA 8 · SCL 9"]
    W1 -->|"0x43"| ANT["LoRa antenna switch"]
    S3 --> U1["UART1<br/>RX 15 · TX 13"]
    U1 --> GPS["LoRa GNSS"]
    S3 --> IR["IR LED (TX 44)"]
```

> Because the card shares the bus, mounting deselects every other chip-select
> first and falls back through 25→16→10→4 MHz. Run only one Port-A I²C reader at
> a time. Never add a second `SPIClass(HSPI)`.

---

## 3. Software prerequisites

- **PlatformIO Core** (`pip install platformio`) or the PlatformIO IDE VS Code
  extension. First build downloads the ESP32 Arduino core + libraries.
- **USB data cable** (not charge-only) and a direct motherboard port.
- **Linux only:** install PlatformIO udev rules so the serial port is stable
  across resets:
  ```bash
  curl -fsSL https://raw.githubusercontent.com/platformio/platformio-core/develop/platformio/assets/system/99-platformio-udev.rules \
    | sudo tee /etc/udev/rules.d/99-platformio-udev.rules
  sudo udevadm control --reload-rules && sudo udevadm trigger
  ```

### Dependencies (auto-installed from `platformio.ini`)

| Library | Purpose |
|---------|---------|
| `m5stack/M5Cardputer`, `M5Unified ≥0.2.8`, `M5GFX ≥0.2.11` | board, display, keyboard |
| `jgromes/RadioLib` | SX1262 LoRa |
| `kkloesener/MFRC522_I2C` | WS1850S RFID2 |
| `m5stack/M5Unit-NFC` | ST25R3916 *(commented out until you enable NFC)* |
| `LSatan/SmartRC-CC1101-Driver-Lib` | CC1101 SubGHz *(optional cap)* |
| `crankyoldgit/IRremoteESP8266` | IR TX/RX |
| `h2zero/NimBLE-Arduino` | BLE scan / GATT / HID |
| `bblanchon/ArduinoJson` | config/data helpers |

---

## 4. Get the code

```bash
git clone https://github.com/<you>/CardOps.git
cd CardOps
mkdir -p .vscode && cp vscode-setup/* .vscode/   # optional editor config
```

Project layout:

```
platformio.ini  partitions_8mb.csv  build.py
src/            core: main.cpp, config.h, ui.*, sdlog.*, prefs.*, gps.*, netid.*, rtcclock.*, session.*, appcfg.*
src/modules/    one file per feature module
tools/          cardops2report.py (host-side report generator)
docs/MANUAL.md  this file
```

---

## 5. Build

```bash
pio run -e cardputer_adv            # Cardputer-Adv (default)
pio run -e cardputer                # original Cardputer v1.1
pio run -e cardputer_adv_badusb     # Adv + BadUSB (TinyUSB, opt-in)
```

After each build, `build.py` merges bootloader + partitions + app into a single
`CardOps-<env>.bin` for field flashing:

```bash
esptool.py --chip esp32s3 -p <PORT> write_flash 0x0 CardOps-cardputer_adv.bin
```

### Enabling the NFC Universal Unit (ST25R3916)

Off by default. To enable:
1. In `src/config.h` set `#define CARDOPS_WITH_ST25R3916 1`.
2. In `platformio.ini` uncomment `m5stack/M5Unit-NFC`.
3. Verify the `VERIFY`-marked read/emulate calls in `src/modules/nfc_st25.cpp`
   against your installed M5Unit-NFC version, then rebuild.

Other optional features are compile flags in `config.h`: `CARDOPS_WITH_CC1101`,
`CARDOPS_WITH_IR`, `CARDOPS_WITH_BLE`, `CARDOPS_WITH_BLE_HID`, `CARDOPS_WITH_TLS`,
`CARDOPS_WITH_NTAG`.

---

## 6. Flashing & troubleshooting

```bash
pio run -e cardputer_adv -t upload
pio device monitor -b 115200
```

CardOps sets `upload_speed = 115200` and `upload_flags = --no-stub` because the
S3's **native USB-CDC drops the port** when esptool (a) renegotiates baud or
(b) loads its stub. Matching the connect speed and skipping the stub avoids
both. Native USB is bulk transfer, so 115200 is *not* slow in practice.

**Manual download mode** (most reliable when auto-reset misbehaves): hold **G0**,
tap **reset** (or replug USB) while holding, release, then run the upload.

| Symptom | Cause | Fix |
|---------|-------|-----|
| `Changing baud rate … No serial data received` | baud renegotiation drops CDC | `upload_speed = 115200` (already set) |
| `Unable to verify flash chip connection` after `Stub running` | stub re-enumerates USB | `upload_flags = --no-stub` (already set) |
| `could not read Username for https://github.com` | bad git dep URL cached | `rm -rf .pio ~/.platformio/.cache`, rebuild |
| Boot loops, `rst:0x7 (TG0WDT_SYS_RST)` | wrong board (PSRAM init on a no-PSRAM module) | ensure `board = esp32-s3-devkitc-1` (default) |
| Black screen after flash | still in download mode | side switch ON, power-cycle without G0 |
| Port vanishes on reset (Linux) | missing udev rules | install rules (§3) |
| `getButton` / M5Unified compile error | old M5Unified | M5Unified ≥0.2.8, M5GFX ≥0.2.11 (already pinned) |
| **"no SD" / card not detected** | exFAT, bus contention, or clock | reformat **FAT32**, reseat contacts-away-from-screen, **System → `r`** to re-mount, try without the Cap |

On boot the serial log prints the version banner and the screen flashes green
once to prove the panel is alive.

---

## 7. First boot & the UI

**Keys** (the Cardputer has no arrow keys — these carry the arrow glyphs):

| Key | Action |
|-----|--------|
| `;` | up |
| `.` | down |
| `,` / `/` | left / right (where used) |
| `Enter` | select / OK |
| `` ` `` or `DEL` | back / cancel |
| `b` | toggle display theme **bench ↔ stealth** (from any menu; persisted) |
| `t` | (on a Scan detail) set shared target |
| `d` | (in Handshake, Active-TX on) send a deauth burst |
| `r` | (in System info) re-mount the SD card |

**Status bar** (top of every screen): battery `%` (`+` while charging) and flags
`G` (GPS fix), `A` (active-TX enabled), `P` (portal enabled), `S` (SD mounted),
plus — when a card is in — SD free space (`…M`) and loot-file count (`L…`). The
main-menu title shows the engagement operator tag when set.

Navigate the main menu with `;`/`.`, `Enter` to open, `` ` `` to back out.
Live-capture screens stream lines with a pinned status row (and, on long sweeps,
a progress bar + ETA); press `` ` `` to stop and return.

---

## 8. Engagement rails & safety

Two master switches in **Settings / RoE** gate everything that transmits or
modifies. They persist across reboots (NVS) and each requires an on-device
confirm to enable.

```mermaid
flowchart TD
    REQ["Module wants to act"] --> KIND{"Passive<br/>or active?"}
    KIND -->|"passive<br/>(scan / sniff / read)"| GO["Run — always allowed"]
    KIND -->|"active<br/>(deauth / TX / write / emulate / HID)"| RAIL{"allowActive / allowPortal<br/>enabled?"}
    RAIL -->|no| BLK["Blocked — rail off"]
    RAIL -->|yes| CFM{"On-device<br/>confirm?"}
    CFM -->|no| BLK
    CFM -->|yes| GO2["Execute"]
```

- **Active TX** — WiFi deauth (to speed up handshake capture) and LoRa TX, plus
  RFID writes/clone and NFC emulation. **Deauth is a denial-of-service** — it
  knocks clients off the AP and can disrupt others on that BSSID. Fire only at
  in-scope devices and budget the disruption into your RoE.
- **Captive portal** — stands up a rogue open AP and captures submitted
  credentials. Only where authorized, with the SSID/pretext agreed in scope.

Set `operator` / `engagement` (in `config.h` or `cardops.ini`); both are written
to `session_*.txt` on the SD at every boot so artifacts trace to an engagement.

---

## 9. SD card: config & output files

**Optional config files you provide:**

| File | Format | Used by |
|------|--------|---------|
| `/cardops/keys.txt` | one 12-hex-char Mifare key per line | RFID2 dump/clone |
| `/cardops/oui.txt` | `AABBCC Vendor name` per line | WiFi scan detail view |
| `/cardops/portal/*.html` | HTML pretext page; must POST fields `u` & `p` to `/login` | Captive portal |
| `/cardops/payloads/*.txt` | DuckyScript | BadUSB (badusb build) |
| `/cardops/cardops.ini` | `key = value` (operator, engagement, active, portal, json, channel, brightness, theme, stealth_host, lora_freq, lora_sf) | boot config (overrides NVS) |

```ini
; /cardops/cardops.ini
operator     = you
engagement   = ACME-2026-001
active       = false        ; master Active-TX rail
portal       = false        ; captive-portal rail
json         = true         ; also write .jsonl captures
channel      = 0            ; 0 = hop, 1..13 = lock
brightness   = 180          ; bench-theme backlight
theme        = bench        ; bench | stealth
stealth_host = Galaxy-S23   ; DHCP hostname presented in stealth
lora_freq    = 868.1
lora_sf      = 7
```

**Output files (auto-named `prefix_NNNN.ext`):**

> Every CardOps CSV (except the WiGLE `wardrive_*.csv`) begins with a stamp line
> `#cardops schema=<name> v=1 fw=<version> op=<operator> ts=<UTC>` before the
> column header. `cardops2report.py` skips it automatically; most CSV tools treat
> a leading `#` line as a comment.

| File | Columns / format |
|------|------------------|
| `scan_*.csv` | `ssid,bssid,channel,rssi,enc,hidden,twins,lat,lon` |
| `probes_*.csv` | `time,sta_mac,rssi,probed_ssid,lat,lon` |
| `wardrive_*.csv` | WiGLE 1.4 |
| `handshake_*.pcap` | 802.11 (DLT 105) — EAPOL/PMKID + beacon |
| `capture_*.pcap` | 802.11 — all frames on the locked channel |
| `hosts_*.csv` / `arp_*.csv` | host discovery / ARP sweep |
| `portscan_*.csv` | `target,port,state` |
| `banners_*.csv` / `httpfp_*.csv` / `snmp_*.csv` / `defcred_*.csv` / `dns_*.csv` | network recon |
| `badges_*.csv` / `dump_*.txt` / `recover_*.txt` | RFID2 |
| `nfc_uid_*.csv` | NFC unit |
| `lora_*.csv` / `lorawan_*.csv` / `mesh_*.csv` | RF |
| `subghz_*.csv` | CC1101 |
| `ble_*.csv` / `gatt_*.csv` | Bluetooth LE |
| `wids_*.csv` | deauth watch |
| `portal_*.csv` | `time,client_ip,user,pass` |
| `session_*.txt` / `summary.txt` / `findings.txt` | engagement stamp, roll-up, flagged captures |

---

## 10. Module reference

The main menu has seven categories:

```mermaid
flowchart TD
    ROOT(["CardOps"])
    ROOT --> W["WiFi"]
    ROOT --> N["Network"]
    ROOT --> RF["RF / Sub-GHz"]
    ROOT --> NFC["NFC / RFID"]
    ROOT --> BLE["Bluetooth LE"]
    ROOT --> USB["USB / HID<br/>(badusb build)"]
    ROOT --> SYS["System"]

    W --- W1["Scan · Recon/probe · Wardrive<br/>Handshake · Packet capture · WIDS<br/>Assoc map · Hidden-SSID · Timed capture"]
    N --- N1["Host discovery · ARP · Port scan<br/>Banners · HTTP fp · TLS · SNMP<br/>Default-creds · DHCP · DNS · mDNS"]
    RF --- RF1["LoRa sweep/sniff · LoRaWAN<br/>Meshtastic · IR · CC1101"]
    NFC --- NFC1["RFID / NFC · Mifare recovery<br/>NFC relay"]
    BLE --- BLE1["Scan · GATT · BLE-HID"]
    USB --- USB1["BadUSB payloads<br/>Mass-storage exfil"]
    SYS --- SYS1["Loot · Web console · Captive portal<br/>Page clone · Honeypot · Stealth<br/>Settings · Set clock · System info"]
```

### WiFi

- **Scan (passive)** — 2.4 GHz AP enumeration sorted by signal; a leading `!`
  marks an **evil-twin candidate** (same SSID, multiple BSSIDs). `Enter` opens a
  detail view (BSSID, channel, RSSI, encryption, OUI vendor if `oui.txt` present,
  twin count); press `t` to set the shared target. GPS-tagged. → `scan_*.csv`.
- **Recon / probe** — promiscuous capture of client **probe requests** (who's
  nearby, what they're looking for); channel-hops unless locked. → `probes_*.csv`.
- **Wardrive (+GPS)** — repeated scans as WiGLE-1.4 CSV, GPS-tagged. → `wardrive_*.csv`.
- **Handshake capture** — lock a target's channel, record **EAPOL/PMKID** + beacon;
  with Active-TX on, `d` sends a short **deauth burst** (DoS) to force a re-handshake.
  Status shows `PMKID!` / `4WAY!` / `partial`; a `.txt` sidecar records the verdict.
  Crack offline: `hcxpcapngtool -o hash.22000 handshake_0001.pcap && hashcat -m 22000 …`.
- **Packet capture** — all 802.11 frames on a locked channel → Wireshark pcap, with
  live unique **device/AP** counters.
- **WIDS (deauth watch)** — passive deauth/disassoc flood detector with a per-second
  rate and `** FLOOD **` flag. → `wids_*.csv`.
- **Assoc map** — passive STA↔BSSID association mapping. → `assoc_*.csv`.
- **Hidden-SSID reveal** — recover cloaked SSIDs from probe/association frames.
- **Timed capture** — run Probe recon / Packet capture / Wardrive for a fixed
  1–60 min, then auto-stop and flush the summary (unattended drop-box; passive
  only; `t-NNs` countdown).

### Network

Joins a target WLAN (SSID/passphrase entered on-device), then runs recon from
inside it. Long sweeps show a **done/total count, ETA, and progress bar**; the
clock auto-syncs over NTP on first join.

- **Host discovery** — ICMP sweep of the local /24 → `hosts_*.csv`.
- **ARP scan** — layer-2 neighbour sweep → `arp_*.csv`.
- **Port scan** — TCP connect scan of a common-ports list (gateway / self / typed
  IP). Connect scans complete the handshake, so the target logs them. → `portscan_*.csv`.
- **Service banners** — grab banners on common ports → `banners_*.csv`.
- **HTTP fingerprint** — sweep /24 for web servers (status/server/title) → `httpfp_*.csv`.
- **TLS cert grabber** — pull and summarize a host's certificate.
- **SNMP** — try common communities → `snmp_*.csv`.
- **Default-creds** — HTTP Basic default-credential check → `defcred_*.csv`.
- **DHCP / gateway** — IP/mask/gw/DNS + captive-portal probe → `netinfo_*.csv`.
- **DNS reverse** — reverse-PTR sweep of the /24 → `dns_*.csv`.
- **mDNS/SSDP/NBNS** — service discovery → `discovery_*.csv`.

### RF / Sub-GHz

- **LoRa sweep/sniff** — RSSI sweep across a band plan, then packet sniff at a
  chosen freq/SF (RSSI/SNR) → `lora_*.csv`. TX probe is gated.
- **LoRaWAN sniffer** — PHY field decode (MType/DevAddr/FCnt) → `lorawan_*.csv`.
- **Meshtastic sniff** — LongFast preset RX, from/to header → `mesh_*.csv`.
- **IR transmit/record** — send saved IR codes via the onboard LED; record needs
  an RX pin wired (`IR_RX_PIN`, unset by default).
- **CC1101 SubGHz** — sweep/sniff/TX on an external CC1101 cap (CS 5, GDO0 4,
  GDO2 6, shares HSPI) → `subghz_*.csv`.

### NFC / RFID

Auto-detects the reader on Port A.

- **RFID / NFC** — Read-UID loop (`badges_*.csv`); **Dump Mifare Classic** (built-in
  + `keys.txt` dictionary per sector → `dump_*.txt`); **Write block** / **Clone UID**
  / **Clone FULL 1K** to a gen1a magic card (all gated); **NTAG/Ultralight** read-write
  + password auth. UID library (`uid_library.csv`) replays a saved UID to a magic card.
- **Mifare key recovery** — dictionary recovery + per-sector key map → `recover_*.txt`.
  On-device crypto1 nested/darkside is **not** implemented (the RFID2 library doesn't
  expose raw nonce transceive); unknown sectors are listed for an offline attack
  (Proxmark/mfoc).
- **NFC relay** — store-and-replay of a captured card (not a live two-device relay).
- **ST25R3916** *(opt-in)* — NFC Universal Unit read + UID emulation (gated).

### Bluetooth LE

- **BLE scan** — NimBLE device scan → `ble_*.csv`.
- **GATT enum** — service/characteristic enumeration → `gatt_*.csv`.
- **BLE-HID** *(gated, `CARDOPS_WITH_BLE_HID=1`)* — advertise as a BT keyboard and
  type an operator line on pairing.

### USB / HID *(badusb build only)*

- **BadUSB payloads** — DuckyScript from `/cardops/payloads/` (see [§13](#13-badusb--duckyscript)).
- **Mass-storage exfil** — present a removable USB drive backed by `/cardops/exfil.img`.

### System

- **Loot browser** — browse `/cardops` (folder title shows file count + total
  size); open text/CSV in a pager (`;`/`.`) or hex view; **flag**, **rename**, or
  delete files without pulling the card.
- **Web console** — remote dashboard over a private AP (see [§11](#11-web-console-remote)).
- **Captive portal** — rogue AP + wildcard DNS + credential-capture page (Portal
  rail). → `portal_*.csv`.
- **Clone web page** — scrape a real page to `/cardops/portal/` for a
  higher-fidelity pretext (you add the capturing form).
- **Honeypot AP** — advertise a decoy AP and log who probes/associates.
- **Stealth mode** — dark, drop-box-friendly capture posture.
- **Settings / RoE** — toggle Active-TX / Portal rails (with confirm), cycle
  channel lock (hop / 1–13), brightness, and **theme** (bench/stealth). Persist to NVS.
- **Set clock** — **NTP** (when joined) or **manual** UTC entry; GPS auto-seeds
  on fix; otherwise timestamps fall back to uptime.
- **System info** — board, MAC (+ active **profile**), SD card type/size, free
  heap, battery; **`r`** re-mounts the SD, **`b`** toggles theme.

---

## 11. Web console (remote)

Starting the console stands up a private **WPA2 admin AP** (password shown on the
device) and serves a small dashboard. Access is two-factor: the AP password plus
a **one-time token** shown on the device screen (regenerated each start).

```mermaid
flowchart LR
    PH["Phone / laptop"] -->|"join WPA2 AP<br/>(Galaxy-S23 in stealth)"| AP["CardOps AP"]
    AP --> LOGIN{"token<br/>matches?"}
    LOGIN -->|no| DENY["Login page"]
    LOGIN -->|yes| DASH["Dashboard"]
    DASH --> P["PASSIVE only:<br/>status · WiFi scan · loot download<br/>summary · safe settings · clock sync"]
    DASH -. "blocked" .-> X["No deauth / portal / TX /<br/>card writes / BadUSB"]
```

The dashboard auto-refreshes live status (battery, SD free, loot count, GPS,
clock, uptime, AP clients, rails, theme, channel), runs a one-tap passive WiFi
scan, browses and downloads loot, shows the session summary, edits `cardops.ini`,
and changes **safe** settings (brightness, theme, JSON export, channel lock) plus
clock sync from the browser's time.

> **Passive by design.** The console cannot remotely arm or fire anything that
> transmits or writes — no deauth, captive portal, LoRa/SubGHz TX, RFID/NFC
> writes or emulation, and no BadUSB. Those keep their on-device rails and
> physical confirm, so nothing bystander-affecting can be triggered over the air.

---

## 12. Stealth profile

In **stealth** mode (toggle `b`, Settings → Theme, or `theme = stealth`) the
device dims to a red night palette **and** presents the network fingerprint of a
Samsung Android phone for authorized blend-in:

```mermaid
flowchart LR
    T{"theme"} -->|bench| B["Real MAC<br/>host 'cardops'<br/>UA 'CardOps/x'<br/>AP 'CardOps-Admin'"]
    T -->|stealth| S["Samsung OUI MAC<br/>host 'Galaxy-S23'<br/>Samsung-Chrome UA<br/>AP 'Galaxy-S23'"]
```

| Signal | Bench | Stealth |
|--------|-------|---------|
| WiFi MAC (STA) | real factory MAC | Samsung IEEE OUI + this device's own lower bytes |
| DHCP hostname | `cardops` | `stealth_host` (default `Galaxy-S23`) |
| HTTP User-Agent | `CardOps/<ver>` | Samsung-Chrome (Galaxy S23 / Android 14) |
| Web-console AP SSID | `CardOps-Admin` | `Galaxy-S23` |

The MAC is installed at boot (via the base-MAC override, so every radio start
inherits it) and re-applies at the next radio start after a toggle. It changes
only the device's **own** fingerprint — it never clones a specific real phone or
spoofs a target's MAC. **System info** shows the active profile and current MAC.

---

## 13. BadUSB & DuckyScript

Built only in `cardputer_adv_badusb` (TinyUSB). Adds a **BadUSB (HID)** menu
entry. Drop DuckyScript `.txt` files in `/cardops/payloads/`, pick one, confirm,
and CardOps types it into the host it's plugged into. Authorized physical-access
assessments only.

**Supported commands:** `REM`, `DELAY <ms>`, `DEFAULTDELAY/DEFAULT_DELAY <ms>`,
`KEYDELAY/STRING_DELAY <ms>`, `DELAY_RANDOM <min> <max>`, `STRING <text>`,
`STRINGLN <text>`, `HOLD <keys>` / `RELEASE`, `REPEAT <n>`, `ENTER`,
`GUI`/`WINDOWS`/`WIN`, `CTRL`/`CONTROL`, `ALT`, `SHIFT`, `TAB`, `ESC`/`ESCAPE`,
`SPACE`, `DELETE`/`DEL`, `BACKSPACE`, `CAPSLOCK`, `UP`/`DOWN`/`LEFT`/`RIGHT`,
`PAGEUP`/`PAGEDOWN`, `HOME`, `END`, `INSERT`, `F1`–`F12`, and modifier combos
(`GUI r`, `CTRL ALT DELETE`). DuckyScript 3.0 control flow is not implemented.

```
REM open a terminal and echo (lab demo)
DELAY 500
GUI r
DELAY 300
STRING notepad
ENTER
DELAY 600
STRINGLN hello from CardOps
```

### USB mass-storage exfil

`USB / HID → Mass-storage exfil` (gated) presents a removable USB drive backed by
`/cardops/exfil.img` (default 16 MB, `CARDOPS_MSC_MB`). The host may offer to
format it on first use — expected. Mount/extract later (`mount -o loop exfil.img`).
Run one of BadUSB keyboard / MSC per session (power-cycle between).

> The BadUSB build uses TinyUSB CDC for serial, so flashing it may need the
> manual G0 + power-cycle.

---

## 14. Companion report tool

`tools/cardops2report.py` (pure Python stdlib) turns an SD capture folder into a
report:

```bash
python3 tools/cardops2report.py /path/to/SD/cardops -o report.md     # Markdown
python3 tools/cardops2report.py /path/to/SD/cardops --html report.html
python3 tools/cardops2report.py /path/to/SD/cardops --json
python3 tools/cardops2report.py /path/to/SD/cardops --oui oui.txt     # vendor enrich
```

It skips the CSV schema-stamp line automatically and summarizes APs/evil-twins,
hosts, open ports, banners, service discovery, handshakes + crackability (with
pcap EAPOL/PMKID counts), recovered RFID keys, portal creds, BLE/LoRa counts, and
operator-flagged findings.

---

## 15. Extending CardOps

```mermaid
flowchart LR
    A["1. src/modules/yourmod.cpp<br/>void yourMod() in namespace mod"] --> B["2. declare in modules.h"]
    B --> C["3. add label + mod::yourMod<br/>to a category in main.cpp"]
    C --> D["4. use ui:: / sdlog:: / gps:: / gFlags"]
```

Use the shared helpers — `ui::` (menu/confirm/textInput/LogPane/progress),
`sdlog::` (`beginCsv`, pcap, `uniquePath`), `gps::`, `clk::`, `netid::` — and gate
anything that transmits/modifies behind `gFlags.allowActive` (or `allowPortal`)
plus a `ui::confirm`. New CSVs should use `sdlog::beginCsv(prefix, schema, header)`
so they carry the schema stamp.

---

## 16. Known limitations

- **No compile-in-CI guarantee here** — maintained with careful static review;
  always run `pio run` after pulling.
- **Deauth / raw TX** depends on the ESP-IDF build permitting injected mgmt
  frames; some builds need the `ieee80211_raw_frame_sanity_check` patch. Passive
  capture is unaffected.
- **ST25R3916 (NFC Universal Unit)** uses M5's newer M5Unit-NFC API; read/emulate
  calls are `VERIFY`-marked and off by default.
- **CC1101** needs an external cap wired to the HSPI bus (CS 5 / GDO0 4 / GDO2 6);
  **IR record** needs an RX pin assigned (`IR_RX_PIN`, unset by default — TX via
  the onboard LED works out of the box).
- **LoRa antenna switch** (PI4IOE5V6408) enable is a sensible default; if the
  SX1262 won't init, check that register sequence for your cap revision.
- **TCP/IP stack fingerprint** (TTL, window size, DHCP option-55 order) is not
  spoofed by the stealth profile — it covers MAC, hostname, User-Agent, and AP
  SSID, which is what passive "who's on my network" tooling keys on.
- **Mifare cloning** requires a compatible **gen1a "magic"** card for block 0.
