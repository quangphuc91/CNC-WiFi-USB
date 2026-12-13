# Developer Guide — AESI TOSHIBA CNC WiFi-USB Bridge

This document contains everything needed to set up a new development PC, understand the firmware architecture, and continue extending the project.

**Author:** Phuc Tran (Felix) — AESI  
**Target Hardware:** Freenove ESP32-S3 Display 4.0 inch Capacitive Touch (`FNK0104S`)  
**Target CNC:** TOSHIBA CNC (Fanuc control, FAT32 USB host port)

---

## 1. Setting Up a New Development PC

### Step 1: Clone the Repository & Create `config.h`
```bash
git clone <your-repo-url>
cd Fanuc_WiFi_USB_Bridge
copy config.example.h config.h   # Windows (or: cp config.example.h config.h)
```
Edit `config.h` with your local WiFi SSID/Password and Web UI login credentials. (`config.h` is listed in `.gitignore` so secrets are never pushed to Git.)

### Step 2: Install Arduino IDE & ESP32 Core
1. Install **Arduino IDE 2.x**.
2. In **File -> Preferences -> Additional Boards Manager URLs**, add:
   `https://espressif.github.io/arduino-esp32/package_esp32_index.json`
3. In **Boards Manager**, install **`esp32` by Espressif Systems (v3.x)**.

### Step 3: Install Required Libraries
Download Freenove's official display repo: https://github.com/Freenove/Freenove_ESP32_S3_Display
Install these two libraries into `Documents/Arduino/libraries/`:
1. **`TFT_eSPI`** (+ Freenove's `TFT_eSPI_Setups`):
   - Open `Documents/Arduino/libraries/TFT_eSPI/User_Setup_Select.h`.
   - Comment out `#include <User_Setup.h>` and uncomment the setup matching **FNK0104S (4.0" 320x480)**.
2. **`FT6336U`** (`FT6336U_CTP_Controller`):
   - Note: `FT6336U.h` defines a global enum `touch = 0`. Never name a global variable `touch`; this project uses `ft6336u`.

### Step 4: Mandatory Arduino IDE `Tools` Settings
| Setting | Required Value | Notes |
| :--- | :--- | :--- |
| **Board** | `ESP32S3 Dev Module` | Native USB-OTG chip |
| **USB Mode** | **`USB-OTG (TinyUSB)`** | **REQUIRED** — compile fails if set to Hardware CDC |
| **USB CDC On Boot** | `Disabled` | Keeps USB clean for MSC only |
| **Flash Size** | `16MB (128Mb)` | FNK0104S has 16 MB Flash |
| **PSRAM** | **`OPI PSRAM`** | **REQUIRED** for 2 MB high-speed upload ring buffer |
| **Partition Scheme** | `Default 4MB with spiffs` or `16M Flash` | Firmware uses ~1.1 MB |

### Step 5: Re-Flashing the Board
Because the firmware calls `tud_disconnect()` in WiFi Mode (so the CNC does not see a USB device), Windows will not automatically show a COM port while the firmware is running. To flash new code:
1. **Hold `BOOT`** button on the board.
2. **Press and release `RST`** button.
3. **Release `BOOT`** button -> ROM bootloader COM port appears -> click **Upload**.

---

## 2. Hardware Pinout (`FNK0104S`)

| Peripheral | Signal | GPIO | Notes |
| :--- | :--- | :---: | :--- |
| **MicroSD (SD_MMC 4-bit)** | CLK / CMD | `38` / `40` | 20 MHz 4-bit bus (`SDMMC_FREQ_DEFAULT`) |
| **MicroSD (SD_MMC 4-bit)** | D0 / D1 / D2 / D3 | `39` / `41` / `48` / `47` | Set `SD_ONE_BIT_MODE true` in `config.h` for 1-bit fallback |
| **Capacitive Touch (`FT6336U`)** | SDA / SCL | `16` / `15` | I2C Addr `0x38` |
| **Capacitive Touch (`FT6336U`)** | RST / INT | `18` / `17` | Portrait raw coords mapped to landscape in `handleTouch()` |
| **TFT Display (`TFT_eSPI`)** | MOSI / SCLK / MISO | `11` / `12` / `13` | Configured via `TFT_eSPI` `User_Setup_Select.h` |
| **TFT Display (`TFT_eSPI`)** | CS / DC / BL | `10` / `46` / `45` | Backlight driven `HIGH` on boot |
| **Native USB-OTG** | D- / D+ | `19` / `20` | Wired directly to onboard USB-C port (no CH340) |

---

## 3. Firmware Architecture

```mermaid
flowchart LR
    Browser["Web Browser (PC / Phone)"] -->|"Port 80: REST API + HTML UI"| WebSrv["Core 1: WebServer (80)"]
    Browser -->|"Port 81: Raw Binary POST"| FastSrv["Core 1: lwip_recv() (81)"]
    FastSrv -->|"32 KB slots (2 MB OPI PSRAM)"| Ring["FreeRTOS Queue (64 slots)"]
    Ring -->|"32 KB DMA Internal SRAM"| Writer["Core 0: sdWriterTask"]
    Writer -->|"Multi-block FATFS write"| SD["MicroSD (SD_MMC 4-bit)"]
    SD <-->|"Raw LBA readRAW/writeRAW"| MSC["TinyUSB USBMSC (Native USB-C)"]
    MSC <-->|"USB Data Cable"| CNC["TOSHIBA CNC (Fanuc)"]
```

### File Structure
- `Fanuc_WiFi_USB_Bridge.ino` — Main firmware: SD_MMC, USB MSC callbacks, Port 80 REST API, Port 81 bare-metal LWIP uploader, 4.0" TFT & Touch state machine, WiFi auto-reconnect monitor.
- `web_ui.h` — Self-contained offline HTML/CSS/JS dashboard stored in `PROGMEM` (zero external CDN dependencies).
- `config.h` — Local secrets & hardware pins (ignored by Git).
- `config.example.h` — Safe template committed to Git.
- `README.md` — End-user setup & operating guide.
- `CHANGELOG.md` — Version history.

### TFT Screen State Machine (`TftScreenMode`)
- `TFT_MODE_MAIN` — Shows WiFi status/IP, SD stats, last file, and main `MOUNT TO CNC` / `EJECT USB` button.
- `TFT_MODE_CONFIRM` — Two-button `CANCEL` / `CONFIRM` dialog (15s auto-cancel timeout).
- `TFT_MODE_UPLOADING` — Incremental progress bar (`< 2 ms` SPI redraw), `%`, `KB/s`, `KB / KB` (touch locked).
- `TFT_MODE_UPLOAD_DONE` — Green completion summary with `HOME` button.

---

## 4. HTTP API Reference

All endpoints except `/`, `/api/auth/check`, and `/api/login` require a valid session token via `X-Auth-Token` header, `CNC_SID` cookie, or `?token=` query parameter (when `WEB_AUTH_ENABLED` is `true`).

| Method & Endpoint | Port | Purpose |
| :--- | :---: | :--- |
| `GET /` | 80 | Serves `INDEX_HTML` (shows Login screen if unauthenticated) |
| `GET /api/auth/check` | 80 | Returns `{ auth_enabled, authenticated }` |
| `POST /api/login` | 80 | Body `{ username, password }` -> returns `{ ok, token }` + sets `CNC_SID` cookie |
| `POST /api/logout` | 80 | Clears active session token |
| `GET /api/status` | 80 | Live telemetry: USB state, SD used/total MB, file count, IP, RSSI, uptime, free heap, USB I/O |
| `GET /api/files` | 80 | Lists root directory files `[{ name, size }, ...]` |
| `POST /upload?name=&size=&token=` | **81** | High-speed raw binary file upload (auto-ejects USB if mounted) |
| `GET /api/download?name=&token=` | 80 | Downloads a file from MicroSD |
| `DELETE /api/delete?name=` | 80 | Deletes a single file (auto-ejects USB if mounted) |
| `POST /api/clear` | 80 | Body `{ password }` -> verifies password, deletes all root files in batches of 64 |
| `POST /api/usb/mount` | 80 | Flushes SD_MMC, mounts USB MSC, triggers `tud_disconnect()` -> `tud_connect()` |
| `POST /api/usb/unmount` | 80 | Ejects USB MSC (`mediaPresent(false)` + `tud_disconnect()`), remounts SD_MMC for ESP32 |

---

## 5. Ideas for Future Releases (Roadmap)

- **Web-based OTA Firmware Update:** Update ESP32 firmware over WiFi without needing `BOOT+RST` physical access at the CNC machine.
- **NVS Settings Page:** Change WiFi SSID/Password and Web Login password from the Web UI (saved in ESP32 `Preferences`/NVS) without reflashing.
- **Auto-Eject Idle Timer:** Optional setting to automatically eject USB from the CNC after N minutes of zero USB read/write activity.
- **Subfolder Support:** Browse and upload into program folders (e.g., `/PART_A/`, `/PART_B/`).
- **G-Code Preview:** Quick preview of the first/last 50 lines of a `.nc` program directly in the Web UI.
