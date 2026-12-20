# CardOps — User Manual

Full installation, build, flashing, and per-module usage reference for the
CardOps assessment firmware on the M5Stack Cardputer-Adv.

> **Authorized use only.** Everything here assumes you are operating under a
> signed rules-of-engagement document or on systems you own. Read
> [Engagement rails & safety](#8-engagement-rails--safety) before using any
> feature that transmits or modifies.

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
11. [BadUSB & DuckyScript](#11-badusb--duckyscript)
12. [Extending CardOps](#12-extending-cardops)
13. [Known limitations](#13-known-limitations)

---

## 1. Overview

CardOps is a single-binary, menu-driven firmware that covers the WiFi recon /
WPA audit / social-engineering / RFID-NFC / LoRa workflow you actually use on an
engagement. All capture output is written to microSD. Features that transmit or
modify (deauth, rogue AP, card writes, HID injection) are disabled by default
and gated behind on-device confirmations.

---

## 2. Hardware & pin map

| Component | Detail |
|-----------|--------|
| Host | Cardputer-Adv — Stamp-S3A (ESP32-S3FN8, 8 MB flash, **no PSRAM**), ST7789V2 240×135, 56-key keyboard, microSD |
| RFID2 Unit | WS1850S, I²C `0x28`, 13.56 MHz, ISO14443A/B |
| NFC Universal Unit | ST25R3916, I²C `0x50`, reader + emulation |
| Cap LoRa-1262 | SX1262 (868–923 MHz) + GNSS |

**Pin map (set in `src/config.h`):**

| Bus | Pins |
|-----|------|
| microSD (HSPI) | SCK 40, MISO 39, MOSI 14, CS 12 |
| Port-A I²C (RFID2 / NFC) | SDA 2, SCL 1 |
| LoRa SX1262 (shares HSPI) | NSS 5, SCK 40, MISO 39, MOSI 14, IRQ/DIO1 4, RST 3, BUSY 6 |
| LoRa antenna switch (PI4IOE5V6408, Wire1) | SDA 8, SCL 9, addr `0x43` |
| LoRa GNSS (UART1) | RX 15, TX 13 |

> The SD card and the LoRa Cap share the HSPI bus (different chip-selects).
> CardOps uses one shared `SPIClass` for both — never add a second
> `SPIClass(HSPI)`. Run only one Port-A I²C reader at a time.

---

## 3. Software prerequisites

- **PlatformIO Core** (`pip install platformio`) or the PlatformIO IDE VS Code
  extension. On first build it downloads the ESP32 Arduino core and all
  libraries automatically.
- **USB data cable** (not charge-only) and a direct motherboard port.
- **Linux only:** install the PlatformIO udev rules so the serial port is stable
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
| `m5stack/M5Unit-NFC` | ST25R3916 (commented out until you enable NFC) |
| `bblanchon/ArduinoJson` | config/data helpers |

---

## 4. Get the code

```bash
git clone https://github.com/<you>/CardOps.git
cd CardOps
# optional: editor config
mkdir -p .vscode && cp vscode-setup/* .vscode/
```

Project layout:
```
platformio.ini  partitions_8mb.csv  build.py
src/            core: main.cpp, config.h, ui.*, sdlog.*, prefs.*, gps.*
src/modules/    one file per feature module
docs/MANUAL.md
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
| Boot loops, `rst:0x7 (TG0WDT_SYS_RST)` in `ets_loader.c` | wrong board (PSRAM init on a no-PSRAM module) | ensure `board = esp32-s3-devkitc-1` (default) |
| Black screen after flash | still in download mode | side switch ON, power-cycle without G0 |
| Port vanishes on reset (Linux) | missing udev rules | install rules (section 3) |
| `getButton` / M5Unified compile error | old M5Unified | M5Unified ≥0.2.8, M5GFX ≥0.2.11 (already pinned) |

On boot the serial log prints `[CardOps] boot vX` → `display up` → `entering
menu`, and the screen flashes green once to prove the panel is alive.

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

**Status bar** (top-right of every screen): battery `%` (`+` while charging) and
flags `G` (GPS fix), `A` (active-TX enabled), `P` (portal enabled), `S` (SD
mounted), plus — when a card is in — SD free space (`…M`) and loot-file count
(`L…`). The main-menu title shows the engagement operator tag when one is set.

**Theme**: *bench* is the default bright white/green; *stealth* is a dim red
palette for low-light / covert use. Toggle with `b`, from **Settings → Theme**,
or set `theme = stealth` in `cardops.ini`.

**Stealth network profile (Samsung Android).** In stealth mode the device also
blends in on the wire/air: its WiFi **MAC** uses a real Samsung IEEE OUI (OUI +
this device's own lower bytes — a generic Samsung device, not a clone of any
real handset), the **DHCP hostname** looks like a Galaxy phone (`Galaxy-S23` by
default, override with `stealth_host=`), outbound **HTTP User-Agent** is a
Samsung-Chrome string, and the **web-console AP** advertises as `Galaxy-S23`
instead of `CardOps-Admin`. Bench mode uses the device's real identity. The MAC
is set at boot and re-applies at the next radio start after a toggle; **System
info** shows the active profile and current MAC. This changes only the device's
own fingerprint for authorized blend-in — it does not impersonate a specific
person or spoof a target's MAC.

Navigate the main menu with `;`/`.`, `Enter` to open a module, `` ` `` to back
out. Live-capture screens stream lines with a pinned status row; press `` ` `` to
stop and return.

---

## 8. Engagement rails & safety

Two master switches in **Settings / RoE** gate everything that transmits or
modifies. They persist across reboots (NVS) and each requires an on-device
confirm to enable:

- **Active TX** — WiFi deauth (used to speed up handshake capture) and LoRa TX,
  plus RFID writes/clone and NFC emulation. **Deauth is a denial-of-service** —
  it knocks clients off the AP and can disrupt others on that BSSID. Fire only
  at in-scope devices and budget the disruption into your RoE.
- **Captive portal** — stands up a rogue open AP and captures submitted
  credentials. Only where authorized, with the SSID/pretext agreed in scope.

Set `CARDOPS_OPERATOR` / `CARDOPS_ENGAGEMENT` in `config.h`; both are written to
`session_*.txt` on the SD at every boot so artifacts trace to an engagement.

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

**Output files (auto-named `prefix_NNNN.ext`):**

> Every CardOps CSV (except the WiGLE `wardrive_*.csv`) begins with a stamp line
> `#cardops schema=<name> v=1 fw=<version> op=<operator> ts=<UTC>` before the
> column header. `cardops2report.py` skips it automatically; most other CSV
> tools treat a leading `#` line as a comment.

| File | Columns / format |
|------|------------------|
| `scan_*.csv` | `ssid,bssid,channel,rssi,enc,hidden,twins,lat,lon` |
| `probes_*.csv` | `time_ms,sta_mac,rssi,probed_ssid` |
| `wardrive_*.csv` | WiGLE 1.4 (`MAC,SSID,AuthMode,FirstSeen,Channel,RSSI,Lat,Lon,Alt,Acc,Type`) |
| `handshake_*.pcap` | 802.11 (DLT 105) — EAPOL/PMKID + beacon |
| `capture_*.pcap` | 802.11 — all frames on the locked channel |
| `portscan_*.csv` | `target,port,state` |
| `badges_*.csv` | `time_ms,uid,sak,type` |
| `dump_*.txt` | per-sector Mifare dump with keys |
| `nfc_uid_*.csv` | `time_ms,uid,sak,atqa` (NFC unit) |
| `lora_*.csv` | `time_ms,freq,sf,rssi,snr,len,payload_hex` |
| `wids_*.csv` | `time_ms,type,src,dst,ch,rssi` |
| `portal_*.csv` | `time_ms,client_ip,user,pass` |

---

## 10. Module reference

### WiFi Scan
Passive 2.4 GHz AP enumeration. Results are sorted by signal; a leading `!`
marks an **evil-twin candidate** (same SSID on multiple BSSIDs). `Enter` on a row
opens a detail view (BSSID, channel, RSSI, encryption, OUI vendor if
`oui.txt` present, twin count). GPS-tagged if the Cap has a fix. → `scan_*.csv`.

### Recon / probe sniff
Promiscuous capture of **probe requests** — the networks nearby client devices
are searching for. A presence/leakage survey of who's in the area. Channel-hops
unless a channel is locked in Settings. → `probes_*.csv`.

### Wardrive (+GPS)
Repeated passive AP scans written as WiGLE-1.4 CSV, tagged with the GPS fix from
the Cap LoRa-1262 when present (blank lat/lon otherwise). Import into WiGLE or a
mapping tool. → `wardrive_*.csv`.

### Handshake capture
1. Select a target AP from a fresh scan. 2. CardOps locks its channel and records
any **EAPOL / PMKID** frames plus the beacon. 3. With **Active TX** on, press `d`
to send a short **deauth burst** (DoS — see rails) to nudge a client into
re-handshaking. Crack offline:
```bash
hcxpcapngtool -o hash.22000 handshake_0001.pcap
hashcat -m 22000 hash.22000 wordlist.txt
```
→ `handshake_*.pcap`.

### Packet capture
General 802.11 capture (all frame types) on a channel you pick and lock → a
Wireshark-readable pcap. For coherent captures, lock the channel in Settings or
enter it when prompted. → `capture_*.pcap`.

### Timed capture
Run a passive collector — **Probe recon**, **Packet capture**, or **Wardrive** —
for a fixed **1 / 5 / 15 / 30 / 60 min**, then auto-stop and flush the session
summary. For unattended drop-box use. All three transmit nothing, so it stays
within a passive RoE. The capture screen shows a `t-NNs` countdown; `` ` ``
still stops it early.

### Port scan
Joins a target WLAN (enter SSID/passphrase on-device), then runs a TCP
**connect** scan of a common-ports list against the gateway, your own host, or a
typed IP. Connect scans complete the TCP handshake, so they are logged by the
target. Long sweeps (this, Host discovery, ARP, HTTP fingerprint, DNS reverse,
Banners) show a **`done/total` count, an ETA, and a progress bar**. On join,
the clock auto-syncs over NTP if it isn't set yet. → `portscan_*.csv`.

### Captive portal
Open rogue AP + wildcard DNS + web server. Pick an SSID and, if you've placed
pretext pages in `/cardops/portal/`, pick one (else the built-in "sign in" page).
Submitted credentials are logged with client IP. Requires **Portal** rail on.
→ `portal_*.csv`.

### RFID / NFC
Auto-detects the reader on Port A.
- **Unit RFID2 (0x28):** Read UID loop (`badges_*.csv`); **Dump Mifare Classic**
  (tries the built-in + `keys.txt` dictionary per sector → `dump_*.txt`); **Write
  block** (gated); **Clone UID only** (gated, gen1a magic card); **Clone FULL 1K**
  — reads every readable sector and writes it to a blank/magic card (gated). The
  menu shows the loaded key count and lets you reload after editing `keys.txt`.
- **NFC Universal Unit (0x50, opt-in):** Read UID and **emulate** a captured
  NFC-A UID (gated).

### LoRa (SX1262)
- **RSSI sweep** across an EU868 + US/AU-edge channel plan — find active LoRa
  channels (edit `kSweep[]` for your band plan).
- **Packet sniff** at a chosen frequency/SF → `lora_*.csv` with RSSI/SNR.
- **TX probe** (gated) — mind regional duty-cycle/band rules.

### WIDS (deauth watch)
Passive detector for **deauth/disassoc floods**. Shows a per-second attack rate,
flags floods (`** FLOOD n/s **`), logs each frame. Use it to confirm a client's
blue-team WIDS fires, catch a rogue jammer during your window, or verify your own
burst landed. → `wids_*.csv`.

### Loot browser
Browse `/cardops` on the SD: enter folders (the title shows the folder's file
count + total size), open CSV/text captures in a scrolling pager (`;`/`.`) or a
hex view, **flag** a file as a finding, **rename** it (field tagging), and delete
files — all without pulling the card.

### Web console
Stands up a private WPA2 AP **CardOps-Admin** (password shown on the device) and
serves a small dashboard. Join the AP, browse to the shown `http://…`, and enter
the **one-time token** shown on the device screen (a second factor; it changes
each time the console starts). From a phone/laptop you get:

- **Live status** — battery, SD free, loot count, GPS fix/sats, clock, uptime, AP
  clients, rails, theme, channel (auto-refreshes).
- **WiFi scan** — one-tap passive scan with an SSID/BSSID/channel/RSSI/enc table.
- **Loot** — browse and download any capture; read the session summary.
- **Safe settings** — brightness, theme, JSON export, channel lock; edit
  `cardops.ini`; **sync the clock** from the browser's time.

**Passive by design.** The console *cannot* remotely arm or fire anything that
transmits or writes — no deauth, captive portal, LoRa/SubGHz TX, RFID/NFC writes
or emulation, and no BadUSB. Those stay behind the on-device rails and physical
confirm, so nothing bystander-affecting can be triggered over the air. Use it as
a remote *eyes + retrieval + housekeeping* console, not a remote trigger.

### Settings / RoE
Toggle Active-TX and Portal rails (with confirm), cycle the channel lock
(hop / 1–13), cycle brightness, and switch the display **theme** (bench/stealth).
All persist to NVS.

### System info
Board, MAC, flash size, free heap, SD status, battery level/charge.

### Set clock
Seed the software clock two ways: **NTP** (when joined to a WLAN — no GPS needed)
or **manual** UTC entry (`YYYYMMDDhhmmss`). GPS also seeds it automatically when
the Cap has a fix; timestamps otherwise fall back to uptime. The clock also
auto-syncs over NTP the first time a module joins a network.

### 0.6 modules (quick reference)
- **Assoc map** (WiFi) — passive STA↔BSSID mapping → `assoc_*.csv`.
- **Target hand-off** — press `t` on a Scan detail view to set the shared
  target; Handshake offers "Use target?" and Packet capture defaults to its
  channel.
- **Handshake quality** — the capture status shows `PMKID!` / `4WAY!` /
  `partial`; a `handshake_*.txt` sidecar records the verdict + GPS.
- **Host discovery** (Network) — ICMP sweep of the local /24 → `hosts_*.csv`.
- **Service banners** — grab banners on common ports of a host → `banners_*.csv`.
- **DHCP / gateway** — IP/mask/gw/DNS + captive-portal probe → `netinfo_*.csv`.
- **mDNS/SSDP/NBNS** — service discovery → `discovery_*.csv`.
- **LoRaWAN sniffer** — PHY field decode (MType/DevAddr/FCnt) → `lorawan_*.csv`.
- **Meshtastic sniff** — LongFast preset RX, from/to header → `mesh_*.csv`.
- **RFID UID library** — captured UIDs saved to `uid_library.csv`; pick one to
  clone to a magic card (gated).
- **Mifare key recovery** — dictionary recovery + per-sector key map →
  `recover_*.txt`. NOTE: on-device crypto1 nested/darkside is *not* implemented
  (the RFID2 library doesn't expose raw nonce transceive); unknown sectors are
  listed for an offline attack (Proxmark/mfoc).
- **BLE scan / GATT** — NimBLE device scan and service/characteristic enum →
  `ble_*.csv`, `gatt_*.csv`.
- **BLE-HID** — advertise as a BT keyboard, type an operator line on pairing
  (gated). Needs `CARDOPS_WITH_BLE_HID=1`.

---

## 11. BadUSB & DuckyScript

Built only in `cardputer_adv_badusb` (TinyUSB). Adds a **BadUSB (HID)** menu
entry. Drop DuckyScript `.txt` files in `/cardops/payloads/`, pick one, confirm,
and CardOps types it into the host it's plugged into. For authorized
physical-access assessments only.

**Supported commands:** `REM`, `DELAY <ms>`, `DEFAULTDELAY/DEFAULT_DELAY <ms>`,
`KEYDELAY/STRING_DELAY <ms>` (per-char typing delay), `DELAY_RANDOM <min> <max>`,
`STRING <text>`, `STRINGLN <text>`, `HOLD <keys>` / `RELEASE` (chorded holds),
`REPEAT <n>`, `ENTER`, `GUI`/`WINDOWS`/`WIN`, `CTRL`/`CONTROL`, `ALT`, `SHIFT`,
`TAB`, `ESC`/`ESCAPE`, `SPACE`, `DELETE`/`DEL`, `BACKSPACE`, `CAPSLOCK`,
`UP`/`DOWN`/`LEFT`/`RIGHT`, `PAGEUP`/`PAGEDOWN`, `HOME`, `END`, `INSERT`,
`F1`–`F12`, and modifier combos (`GUI r`, `CTRL ALT DELETE`). DuckyScript 3.0
control flow (`IF`/`WHILE`/variables) is not implemented.

### USB mass-storage exfil (badusb build)
`USB / HID → Mass-storage exfil` (gated) presents a removable USB drive backed by
`/cardops/exfil.img` (default 16 MB, `CARDOPS_MSC_MB`). The host may offer to
format it on first use — expected. Files the host writes land in the image;
mount/extract it later on your box (`mount -o loop exfil.img`). Needs no raw-SD
block driver. Run one of BadUSB keyboard / MSC per session (power-cycle between).

---

## 14. Companion tool & runtime config

**Report generator** (`tools/cardops2report.py`, pure stdlib):
```bash
python3 tools/cardops2report.py /path/to/SD/cardops -o report.md
python3 tools/cardops2report.py /path/to/SD/cardops --json
```
Summarizes APs/evil-twins, hosts, open ports, banners, service discovery,
handshakes + crackability, recovered RFID keys, portal creds, BLE/LoRa counts,
and operator-flagged findings.

**`/cardops/cardops.ini`** (optional) sets per-engagement defaults at boot,
overriding saved NVS values:
```ini
operator   = you
engagement = ACME-2026-001
active     = false
portal     = false
json       = true
channel    = 0
brightness = 180
lora_freq  = 868.1
lora_sf    = 7
```

Example (`/cardops/payloads/demo.txt`):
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
Flashing note: the BadUSB build uses TinyUSB CDC for serial, so flashing it may
need the manual G0 + power-cycle.

---

## 12. Extending CardOps

Add a module in four steps:
1. Create `src/modules/yourmod.cpp` with `void yourMod() { ... }` in
   `namespace mod`.
2. Declare it in `src/modules/modules.h`.
3. Add a label + `mod::yourMod` to the `labels`/`fns` arrays in `src/main.cpp`.
4. Use the shared helpers: `ui::` (menu/confirm/textInput/LogPane),
   `sdlog::` (CSV append, pcap, `uniquePath`), `gps::`, and the `gFlags` rails.

Gate anything that transmits/modifies behind `gFlags.allowActive` (or
`allowPortal`) plus a `ui::confirm`.

---

## 13. Known limitations

- **No compile-in-CI guarantee here** — the project is maintained with careful
  static review; always run `pio run` after pulling.
- **Deauth / raw TX** depends on the ESP-IDF build permitting injected mgmt
  frames; some builds need the `ieee80211_raw_frame_sanity_check` patch. Passive
  capture is unaffected.
- **ST25R3916 (NFC Universal Unit)** uses M5's newer M5Unit-NFC API; the
  read/emulate calls are `VERIFY`-marked and off by default.
- **LoRa antenna switch** (PI4IOE5V6408) enable is a sensible default; if the
  SX1262 won't init, check that register sequence for your cap revision.
- **CC1101 / IR** are not included (need specific cap hardware).
- Card cloning requires a compatible **gen1a "magic"** Mifare card for block 0.
