#pragma once

// ============================================================================
// PROJECT CONFIG TEMPLATE: AESI - TOSHIBA CNC WIFI-TO-USB BRIDGE (FNK0104S)
// Copy this file to "config.h" and fill in your real WiFi & Web credentials.
// ============================================================================

// --- 1. LOCAL WIFI SETTINGS ---
// Enter your local WiFi SSID and password:
#define WIFI_SSID              "YOUR_WIFI_SSID"
#define WIFI_PASSWORD          "YOUR_WIFI_PASSWORD"

// Auto-reconnect interval when WiFi connection is lost (milliseconds)
#define WIFI_RETRY_INTERVAL_MS 10000

// Local mDNS hostname (accessible at http://aesi-toshiba.local)
#define MDNS_HOSTNAME          "aesi-toshiba"

// --- 2. DISPLAY & TOUCH ENABLE SWITCHES ---
// Set to 1 to enable the 4.0" TFT display and FT6336U capacitive touch.
// Set to 0 if you want to test WiFi + USB MSC before installing display libs.
#define ENABLE_DISPLAY  1
#define ENABLE_TOUCH    1

// --- 3. FREENOVE FNK0104S HARDWARE PINOUT (4.0 INCH ESP32-S3) ---
// Onboard MicroSD slot (SD_MMC 4-bit bus)
#define SD_MMC_CLK_PIN  38
#define SD_MMC_CMD_PIN  40
#define SD_MMC_D0_PIN   39
#define SD_MMC_D1_PIN   41
#define SD_MMC_D2_PIN   48
#define SD_MMC_D3_PIN   47

// Set to true if your microSD card is unstable in 4-bit mode (uses 1-bit mode)
#define SD_ONE_BIT_MODE false

// Capacitive Touch Controller FT6336U (I2C)
#define TOUCH_SDA_PIN   16
#define TOUCH_SCL_PIN   15
#define TOUCH_RST_PIN   18
#define TOUCH_INT_PIN   17

// TFT Backlight & Orientation
#define TFT_BL_PIN      45
#define SCREEN_WIDTH    480
#define SCREEN_HEIGHT   320
// Landscape rotation: 1 or 3 (swap 1 <-> 3 if display is upside down)
#define SCREEN_ROTATION 1

// --- 4. USB MASS STORAGE DESCRIPTORS (SEEN BY TOSHIBA CNC) ---
#define USB_VENDOR_ID   "AESI"            // Max 8 characters
#define USB_PRODUCT_ID  "TOSHIBA_CNC_USB" // Max 16 characters
#define USB_PRODUCT_REV "1.0"             // Max 4 characters

// Allow the CNC machine to write back to the SD card (e.g., program backup):
// true = Read & Write (recommended for Fanuc), false = Read-Only
#define USB_WRITABLE    true

// --- 5. WEB AUTHENTICATION (USERNAME & PASSWORD) ---
// Set WEB_AUTH_ENABLED to true to require login before accessing/uploading files
#define WEB_AUTH_ENABLED true
#define WEB_AUTH_USER    "admin"
#define WEB_AUTH_PASS    "change_me"
