<div align="center">

# CardOps

**A lean, menu-driven red-team *assessment* firmware for the M5Stack Cardputer-Adv.**

WiFi recon · WPA audit · captive-portal SE · RFID/NFC · LoRa · WIDS · BadUSB —
one binary, SD logging, a remote web console, and built-in engagement rails.

`ESP32-S3` · `PlatformIO` · `Arduino` · `v0.10.0` · MIT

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
> The stealth profile (below) blends in only by changing the device's **own**
> fingerprint — it does not clone or impersonate a specific person's device.

---

## What it does

| Area | Modules |
|------|---------|
| **WiFi** | AP scan (sorted, evil-twin, OUI, GPS, target hand-off) · probe recon · wardrive · WPA handshake/PMKID + crackability + deauth auto-chain · packet→pcap with live unique device/AP counters · WIDS · assoc map · hidden-SSID reveal · **timed/unattended capture** |
| **Network** | host discovery · ARP scan · port scan · banner grab · HTTP fingerprint · TLS cert grabber · SNMP · default-creds · DHCP recon · DNS reverse · mDNS/SSDP/NBNS *(long sweeps show progress + ETA)* |
| **RF / Sub-GHz** | LoRa-1262 sweep/sniff/TX · LoRaWAN decode · Meshtastic sniff · IR TX/record-replay · CC1101 SubGHz |
| **NFC/RFID** | RFID2: UID read, Mifare dump/write/clone/full-clone, UID library, key recovery, NTAG/Ultralight R/W+pwd · NFC relay · ST25R3916 read+emulate *(opt-in)* |
| **Bluetooth LE** | device scanner · GATT enumeration · BLE-HID wireless keystrokes *(gated)* |
| **USB** | BadUSB/DuckyScript (extended) · USB mass-storage exfil *(opt-in build)* |
| **Social eng.** | Captive portal + operator pretext pages + page cloner → credential capture |
| **Remote** | **Web console** over a private SoftAP: live status, passive WiFi scan, loot browse/download, session summary, safe settings, clock sync — token-gated, **passive by design** (cannot remotely arm any active/TX/write action) |
| **Platform** | categorized menu · loot browser (text/hex/flag/rename) · honeypot AP · stealth drop-box · **Samsung-Android stealth profile** · status bar (SD free / loot count / op) · theme toggle (bench/stealth) · GPS + NTP ISO timestamps · `cardops.ini` · session summary · CSV schema stamping · JSON export · low-battery auto-dim |
| **Companion** | `tools/cardops2report.py` — turn an SD capture folder into a Markdown / HTML / JSON report |

Full details and step-by-step usage: **[docs/MANUAL.md](docs/MANUAL.md)**.
Release history: **[CHANGELOG.md](CHANGELOG.md)**.

## Hardware

| | |
|---|---|
| **Host** | M5Stack **Cardputer-Adv** (Stamp-S3A / ESP32-S3FN8, 8 MB flash, no PSRAM). Also builds for the original Cardputer v1.1. |
| **Add-ons (optional)** | Unit **RFID2** (U031-B, I²C `0x28`) · **NFC Universal Unit** (U216, ST25R3916, I²C `0x50`) · **Cap LoRa-1262** (U214, SX1262 + GNSS) |
| **Storage** | microSD, **FAT32** (all capture output + optional config files) |

One Port-A I²C reader at a time; the LoRa Cap uses the Cap connector and shares
the microSD's HSPI bus. See the manual for the full pin map.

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

### microSD not detected?

The microSD shares the HSPI bus with the LoRa/CC1101 Cap, so mounting is
hardened (bus deselect + a 25→16→10→4 MHz clock fallback). If it still won't
mount: the card must be **FAT32** (the Arduino SD library can't read exFAT, so
64 GB+ cards need reformatting), seated contacts-away-from-screen, and you can
force a re-mount from **System → `r`** (which also shows the detected card
type/size). Trying without the Cap attached isolates bus-loading issues.

## SD card layout

```
/cardops/
├── <capture>_*.csv / *.pcap / *.txt   # auto-named per run; CSVs carry a
│                                       #   "#cardops schema=… fw=… op=… ts=…" stamp
├── session_*.txt                      # engagement stamp written at boot
├── summary.txt                        # rolling session roll-up
├── findings.txt                       # operator-flagged captures
├── uid_library.csv                    # captured RFID UIDs (replayable)
├── cardops.ini      (optional)        # runtime config (operator/rails/theme/LoRa)
├── keys.txt         (optional)        # extra Mifare keys, one 12-hex per line
├── oui.txt          (optional)        # "AABBCC Vendor" lines for scan detail
├── portal/*.html    (optional)        # captive-portal pretext pages
├── payloads/*.txt   (optional)        # BadUSB DuckyScript (badusb build)
└── exfil.img        (generated)       # USB mass-storage image (badusb build)
```

### Companion report tool

```bash
python3 tools/cardops2report.py /path/to/SD/cardops -o report.md    # Markdown
python3 tools/cardops2report.py /path/to/SD/cardops --html report.html
python3 tools/cardops2report.py /path/to/SD/cardops --json          # JSON
```
Pure stdlib; skips the CSV schema-stamp line automatically. Summarizes APs,
evil-twins, hosts/services, handshakes and their crackability, recovered RFID
keys, portal creds, BLE/LoRa, and flagged findings. `--oui` enriches vendors;
pcap packet/EAPOL/PMKID counts are included.

### Optional `cardops.ini`

```ini
operator     = you
engagement   = ACME-2026-001
active       = false        ; master Active-TX rail (deauth/TX/writes/HID)
portal       = false        ; captive-portal rail
json         = true         ; also write .jsonl captures
channel      = 0            ; 0 = hop, 1..13 = lock
brightness   = 180          ; bench-theme backlight
theme        = bench        ; bench | stealth (stealth = dim red + Samsung profile)
stealth_host = Galaxy-S23   ; DHCP hostname presented in stealth mode
lora_freq    = 868.1
lora_sf      = 7
```

## Stealth profile

In **stealth** mode (theme toggle `b`, Settings → Theme, or `theme = stealth`)
the device both dims to a red night palette **and** presents the network
fingerprint of a Samsung Android phone during authorized blend-in:

- WiFi **MAC** (STA) uses a real Samsung IEEE OUI + this device's own lower bytes
- **DHCP hostname** looks like a Galaxy handset (`stealth_host`)
- outbound **HTTP User-Agent** is a current Samsung-Chrome string
- the **web-console AP** advertises as `Galaxy-S23`

Bench mode restores the device's real identity. It changes only the device's
**own** fingerprint — it never clones a specific real phone or a target's MAC.
**System → info** shows the active profile and current MAC.

## Repository layout

```
platformio.ini        envs: cardputer_adv, cardputer, cardputer_adv_badusb
partitions_8mb.csv    single-OTA + SPIFFS + coredump
build.py              esptool merge_bin post-step
src/                  firmware source (core + src/modules/*)
src/netid.*           stealth network-identity layer
docs/MANUAL.md        full install & usage manual
tools/                host-side report generator
vscode-setup/         editor config templates (copy into .vscode/)
```

## Roadmap

- 802.11ax/6 GHz scanning if a future Cardputer radio supports it
- Optional gated `stealth_mac=` override for a known operator-controlled decoy
- Pluggable report templates (HTML themes) for `cardops2report.py`

## License

MIT — see [LICENSE](LICENSE). CardOps is original code, **not** a Bruce fork.
Third-party build-time libraries keep their own licenses.
