// =============================================================================
//  config.h - compile-time configuration & engagement safety rails
// =============================================================================
#pragma once
#include <Arduino.h>

// ---- Display geometry (Cardputer Adv / v1.1 share the ST7789V2 240x135) ----
#define SCR_W 240
#define SCR_H 135

// ---- Cardputer keyboard navigation map -------------------------------------
// The Cardputer has no dedicated arrow keys; these are the keys silk-screened
// with arrow glyphs. Enter = OK, backtick (`) = Back/Esc.
#define KEY_UP     ';'
#define KEY_DOWN   '.'
#define KEY_LEFT   ','
#define KEY_RIGHT  '/'
#define KEY_BACK   '`'

// ---- Port A (Grove) I2C: RFID2 / NFC Universal Unit ------------------------
// Cardputer Grove Port A: SDA=G2, SCL=G1.
#define PORTA_SDA      2
#define PORTA_SCL      1
#define RFID2_ADDR     0x28    // WS1850S (MFRC522-compatible)
#define NFC_UNIV_ADDR  0x50    // ST25R3916 (NFC Universal Unit / Unit NFC U216)

// ---- Cap LoRa-1262 (SX1262) on the Cardputer-Adv Cap connector -------------
#define LORA_SCK       40
#define LORA_MISO      39
#define LORA_MOSI      14
#define LORA_NSS        5
#define LORA_IRQ        4      // DIO1
#define LORA_RST        3
#define LORA_BUSY       6
// Antenna-switch IO expander (PI4IOE5V6408) on the Cap's own I2C bus
#define LORA_IOE_SDA    8
#define LORA_IOE_SCL    9
#define LORA_IOE_ADDR  0x43
#define LORA_GPS_RX    15      // GNSS UART (shared with wardrive GPS)
#define LORA_GPS_TX    13
// Default LoRa radio params (EU868 / US915-ish defaults; set per region/RoE)
#define LORA_DEF_FREQ   868.0f
#define LORA_DEF_BW     125.0f
#define LORA_DEF_SF     7
#define LORA_DEF_CR     5

// Build the ST25R3916 (NFC Universal Unit) backend. OFF by default so the first
// build is clean with just RadioLib + MFRC522_I2C. To enable: set this to 1 AND
// uncomment the m5stack/M5Unit-NFC line in platformio.ini, then verify the
// read/emulate calls in nfc_st25.cpp against your installed M5Unit-NFC version.
#ifndef CARDOPS_WITH_ST25R3916
#define CARDOPS_WITH_ST25R3916  0
#endif

// BLE suite (NimBLE). If NimBLE causes build trouble, set CARDOPS_WITH_BLE 0 for
// a clean build without the Bluetooth menu. BLE-HID (keyboard) is version-
// sensitive; disable it alone with CARDOPS_WITH_BLE_HID 0 if it won't compile.
#ifndef CARDOPS_WITH_BLE
#define CARDOPS_WITH_BLE      1
#endif
#ifndef CARDOPS_WITH_BLE_HID
#define CARDOPS_WITH_BLE_HID  1
#endif

// ---- IR (Cardputer onboard IR LED) ----------------------------------------
#define IR_TX_PIN   44     // Cardputer IR transmit LED (verify on your unit)
#define IR_RX_PIN   -1     // set to an IR receiver GPIO to enable record; -1 = none

// ---- CC1101 SubGHz cap (shares the HSPI bus; mutually exclusive w/ LoRa cap)
#define CC1101_CS    5     // reuses the Cap NSS line (no LoRa + CC1101 at once)
#define CC1101_GDO0  4     // reuses the Cap IRQ line
#define CC1101_GDO2  6

// Feature macros for library-heavy modules. If a lib/API breaks the build,
// set the matching one to 0 for a clean image; the module becomes a stub.
#ifndef CARDOPS_WITH_IR
#define CARDOPS_WITH_IR      1
#endif
#ifndef CARDOPS_WITH_CC1101
#define CARDOPS_WITH_CC1101  1
#endif
#ifndef CARDOPS_WITH_TLS
#define CARDOPS_WITH_TLS     1
#endif
// NTAG/Ultralight write + PWD_AUTH use lower-level MFRC522_I2C calls
// (MIFARE_Ultralight_Write / PCD_TransceiveData). If your lib fork lacks them
// and rfid_nfc.cpp won't build, set this to 0 (read still works).
#ifndef CARDOPS_WITH_NTAG
#define CARDOPS_WITH_NTAG    1
#endif

// ---- SD / logging ----------------------------------------------------------
#define SD_CS_PIN      12   // Cardputer microSD chip-select (SPI)
#define SD_SCK_PIN     40
#define SD_MISO_PIN    39
#define SD_MOSI_PIN    14
#define LOG_ROOT       "/cardops"

// ---- ENGAGEMENT RAILS ------------------------------------------------------
//  These are intentional friction, not security. They keep an authorized tool
//  from firing active/disruptive transmissions by accident. Set in the on-device
//  Settings menu or override here before building.
//
//  CARDOPS_ALLOW_ACTIVE  - master switch for anything that transmits frames
//                          (deauth used for handshake capture). OFF by default.
//  CARDOPS_ALLOW_PORTAL  - master switch for the captive-portal credential
//                          capture (authorized social-engineering only).
#ifndef CARDOPS_ALLOW_ACTIVE
#define CARDOPS_ALLOW_ACTIVE   0
#endif
#ifndef CARDOPS_ALLOW_PORTAL
#define CARDOPS_ALLOW_PORTAL   0
#endif

// Operator/engagement tag stamped into every log file header.
#define CARDOPS_OPERATOR  "operator"
#define CARDOPS_ENGAGEMENT "UNSET-ROE"

// Runtime-mutable mirrors of the rails (toggled from Settings menu).
struct RuntimeFlags {
  bool allowActive = CARDOPS_ALLOW_ACTIVE;
  bool allowPortal = CARDOPS_ALLOW_PORTAL;
  uint8_t fixedChannel = 0;   // 0 = hop, 1..14 = lock
  uint8_t brightness   = 180; // display backlight 0..255 (bench theme)
  bool jsonExport = false;    // write .jsonl alongside .csv when set
  uint8_t theme    = 0;       // 0 = bench (bright), 1 = stealth (dim red)
};
extern RuntimeFlags gFlags;

// Optional auto-stop deadline (millis) for timed/unattended captures. 0 = run
// until the operator presses Back. Long passive capture loops honor this so a
// drop-box run ends itself. Set by mod::timedCapture(), cleared when it returns.
extern volatile uint32_t gCaptureDeadline;

// Shared WiFi target, set from Scan/Recon and consumed by Handshake/Portal/
// Packet capture. Valid when `set` is true.
struct WifiTarget {
  bool    set = false;
  uint8_t bssid[6] = {0};
  char    ssid[33] = {0};
  uint8_t channel = 0;
  uint8_t client[6] = {0};    // optional associated STA (0 = none/broadcast)
  bool    haveClient = false;
};
extern WifiTarget gTarget;

// Optional SD file of extra Mifare keys (one 12-hex-char key per line), merged
// with the built-in dictionary at dump time.
#define KEYS_FILE  LOG_ROOT "/keys.txt"
