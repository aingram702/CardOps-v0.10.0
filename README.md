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
| **WiFi** | AP scan (sorted, evil-twin flag, OUI, GPS-tagged) · probe/presence recon · wardrive (WiGLE CSV) · WPA handshake/PMKID capture · general packet→pcap · WIDS deauth watch |
| **Network** | TCP connect port scan of a joined WLAN |
| **Social eng.** | Captive portal with operator pretext pages → credential capture |
| **RFID/NFC** | Unit RFID2 (WS1850S): UID read, Mifare Classic dump, block write, UID + full 1K clone · NFC Universal Unit (ST25R3916): read + emulate *(opt-in)* |
| **Sub-GHz** | Cap LoRa-1262 (SX1262): RSSI sweep, packet sniff, gated TX probe |
| **USB** | BadUSB / DuckyScript HID injection *(opt-in build)* |
| **Workflow** | On-device loot browser · persistent settings · battery/status bar · SD logging with engagement stamp |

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
├── keys.txt         (optional)        # extra Mifare keys, one 12-hex per line
├── oui.txt          (optional)        # "AABBCC Vendor" lines for scan detail
├── portal/*.html    (optional)        # captive-portal pretext pages
└── payloads/*.txt   (optional)        # BadUSB DuckyScript (badusb build)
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
