<div align="center">

# CardOps

**A lean, menu-driven red-team *assessment* firmware for the M5Stack Cardputer-Adv.**

WiFi recon · WPA audit · captive-portal SE · RFID/NFC · LoRa · WIDS · BadUSB — one binary, SD logging, built-in engagement rails.

`ESP32-S3` · `PlatformIO` · `Arduino` · MIT

</div>

---

> ## ⚠️ Authorized use only
> CardOps is for penetration tests conducted under a signed **rules-of-engagement
> (RoE)** document, or for CTF / lab systems **you own**. Several features
> transmit or modify things that affect other devices (deauth, rogue AP,
> card writes, HID injection); they are **off by default** and gated behind an
> on-device confirm. You are responsible for operating within the law and your
> scope. No warranty — see [LICENSE](LICENSE).
>
> CardOps deliberately omits bystander-harassment features (e.g. BLE
> advertisement spam): they have no assessment value and hit uninvolved people.

---

## What it does

| Area | Modules |
|------|---------|
| **WiFi** | AP scan (sorted, evil-twin, OUI, GPS, target hand-off) · probe recon · wardrive · WPA handshake/PMKID + crackability + **deauth auto-chain** · packet→pcap · WIDS · assoc map · **hidden-SSID reveal** |
| **Network** | host discovery · **ARP scan** · port scan · banner grab · **HTTP fingerprint** · **TLS cert grabber** · **SNMP** · **default-creds** · DHCP recon · **DNS reverse** · mDNS/SSDP/NBNS |
| **RF / Sub-GHz** | LoRa-1262 sweep/sniff/TX · LoRaWAN decode · Meshtastic sniff · **IR** TX/record-replay · **CC1101** SubGHz |
| **NFC/RFID** | RFID2: UID read, Mifare dump/write/clone/full-clone, UID library, key recovery, **NTAG/Ultralight R/W+pwd** · **NFC relay** · ST25R3916 read+emulate *(opt-in)* |
| **Bluetooth LE** | device scanner · GATT enumeration · BLE-HID wireless keystrokes *(gated)* |
| **USB** | BadUSB/DuckyScript (extended) · USB mass-storage exfil *(opt-in build)* |
| **Social eng.** | Captive portal + operator pretext pages + **page cloner** → credential capture |
| **Platform** | categorized menu · loot browser (text/hex/flag) · **Web UI over SoftAP** (loot download/config) · **honeypot AP** · **stealth drop-box** · GPS/ISO timestamps · software clock · `cardops.ini` · session summary · JSON export · low-battery auto-dim |
| **Companion** | `tools/cardops2report.py` — turn an SD capture folder into a Markdown/JSON report |

Full details and step-by-step usage: **[docs/MANUAL.md](docs/MANUAL.md)**.

## Hardware

| | |
|---|---|
| **Host** | M5Stack **Cardputer-Adv** (Stamp-S3A / ESP32-S3FN8, 8 MB flash, no PSRAM). Also builds for the original Cardputer v1.1. |
| **Add-ons (optional)** | Unit **RFID2** (U031-B, I²C `0x28`) · **NFC Universal Unit** (U216, ST25R3916, I²C `0x50`) · **Cap LoRa-1262** (U214, SX1262 + GNSS) |
| **Storage** | microSD (all capture output + optional config files) |

One Port-A I²C reader at a time; the LoRa Cap uses the Cap connector and can
coexist. See the manual for the full pin map.

## Quick start

```bash
# 1. PlatformIO (CLI or the VS Code extension)
pip install platformio

# 2. build
pio run -e cardputer_adv

# 3. flash  (see note below if the upload stalls)
pio run -e cardputer_adv -t upload

# 4. watch boot
pio device monitor -b 115200
```

A merged single-image `CardOps-cardputer_adv.bin` is also produced for field
flashing with `esptool`.

### Flashing note (important for the Cardputer-Adv)

The S3's **native USB-CDC** drops the port when `esptool` renegotiates baud or
loads its stub. CardOps pins the upload at `115200` and uses `--no-stub` in
`platformio.ini` to avoid both — this is why the config looks "slow" (it isn't;
native USB is bulk transfer). If an upload still stalls, put the board in
download mode manually: **hold G0, tap reset, release, then upload.** Full
troubleshooting table in the manual.

### BadUSB build (opt-in)

```bash
pio run -e cardputer_adv_badusb -t upload   # TinyUSB; adds the HID menu
```

## SD card layout

```
/cardops/
├── <capture>_*.csv / *.pcap / *.txt   # auto-named per run
├── session_*.txt                      # engagement stamp written at boot
├── summary.txt                        # rolling session roll-up
├── findings.txt                       # operator-flagged captures
├── uid_library.csv                    # captured RFID UIDs (replayable)
├── cardops.ini      (optional)        # runtime config (operator/rails/LoRa)
├── keys.txt         (optional)        # extra Mifare keys, one 12-hex per line
├── oui.txt          (optional)        # "AABBCC Vendor" lines for scan detail
├── portal/*.html    (optional)        # captive-portal pretext pages
├── payloads/*.txt   (optional)        # BadUSB DuckyScript (badusb build)
└── exfil.img        (generated)       # USB mass-storage image (badusb build)
```

### Companion report tool

```bash
python3 tools/cardops2report.py /path/to/SD/cardops -o report.md   # Markdown
python3 tools/cardops2report.py /path/to/SD/cardops --json         # JSON
```
Pure stdlib; summarizes APs, evil-twins, hosts/services, handshakes and their
crackability, recovered RFID keys, portal creds, BLE/LoRa, and flagged findings.

### Optional `cardops.ini`

```ini
operator   = you
engagement = ACME-2026-001
active     = false     ; master Active-TX rail
portal     = false
json       = true      ; also write .jsonl captures
channel    = 0         ; 0 = hop, 1..13 = lock
brightness = 180
lora_freq  = 868.1
lora_sf    = 7
```

## Repository layout

```
platformio.ini        envs: cardputer_adv, cardputer, cardputer_adv_badusb
partitions_8mb.csv    single-OTA + SPIFFS + coredump
build.py              esptool merge_bin post-step
src/                  firmware source (core + src/modules/*)
docs/MANUAL.md        full install & usage manual
vscode-setup/         editor config templates (copy into .vscode/)
```

## Roadmap

- CC1101 SubGHz module (pending a confirmed cap pinout)
- GPS-tag handshake/recon logs
- OUI vendor column inline in the scan list

## License

MIT — see [LICENSE](LICENSE). CardOps is original code, **not** a Bruce fork.
Third-party build-time libraries keep their own licenses.
