# AESI — TOSHIBA CNC WiFi-to-USB Bridge (Freenove FNK0104S 4.0" ESP32-S3)

Turns a **Freenove ESP32-S3 Display 4.0 inch Touch (FNK0104S)** board into a wireless WiFi-to-USB bridge for transferring G-code programs to the **AESI TOSHIBA CNC** machine (Fanuc control) without manually plugging and unplugging a USB flash drive.

---

## 1. Workflow

1. **Idle / WiFi Mode (Default):**
   - The USB data lines are disconnected (`tud_disconnect()`), so the Fanuc CNC does **not** see any USB device.
   - Open the ESP32 web interface (`http://<IP>` shown on the 4.0" screen, or `http://aesi-toshiba.local`) and sign in on the built-in **Login Screen** (session token authentication — no browser Basic Auth popup).
   - View live device telemetry (SD used/free storage bar, WiFi RSSI, IP, uptime, free RAM, USB I/O activity, and session log).
   - Upload G-code file(s) with confirmation modal before writing.
2. **Mount to CNC:**
   - Click **MOUNT TO CNC (CONNECT USB)** (with confirmation modal) on the Web UI or tap **MOUNT TO CNC (USB ON)** on the 4.0" touchscreen.
   - The ESP32 flushes all FATFS buffers to the SD card, enables USB Mass Storage mode, and triggers a USB reconnect (`tud_disconnect()` -> `tud_connect()`).
   - The Fanuc CNC immediately detects the SD card as a standard USB flash drive containing your new program(s).
3. **Read on Fanuc CNC:**
   - Read/copy the G-code program into Fanuc CNC memory as usual.
4. **Eject USB & File Management Safety:**
   - Click **EJECT USB** (with confirmation warning) to disconnect USB from the CNC.
   - **Auto-Eject Safety:** If you forget to eject USB, confirming a new file upload automatically ejects USB from the CNC first before writing.
   - **Delete & Clear All Protection:** Deleting a single file requires confirmation; **Clear All** requires **re-entering your password** (verified server-side on ESP32).

---

## 2. Setup & Flashing Instructions

### A. Install Libraries (from Freenove Repository)
1. Download the official repo: https://github.com/Freenove/Freenove_ESP32_S3_Display
2. Install the **ESP32 board package (v3.x recommended)** in Arduino IDE (`Boards Manager` -> `esp32` by Espressif).
3. Install the two libraries provided in Freenove's repository:
   - `TFT_eSPI` + `TFT_eSPI_Setups` (open `User_Setup_Select.h` inside `TFT_eSPI` and uncomment the setup matching your **FNK0104S 4.0"** model).
   - `FT6336U` (I2C capacitive touch driver).
   - *(Tip: To test WiFi + USB MSC first without setting up the screen, set `ENABLE_DISPLAY` and `ENABLE_TOUCH` to `0` in `config.h`.)*

### B. Configure WiFi & Web Login
Edit `config.h` and set your shop WiFi credentials and web login:
```cpp
#define WIFI_SSID        "YOUR_SHOP_WIFI"
#define WIFI_PASSWORD    "YOUR_WIFI_PASSWORD"

#define WEB_AUTH_ENABLED true
#define WEB_AUTH_USER    "admin"
#define WEB_AUTH_PASS    "123456"
```
*(If WiFi is lost or unavailable, the screen displays `STATUS: WIFI DISCONNECTED!` and automatically retries reconnecting every 10 seconds in the background — no standalone AP is created.)*

### C. Arduino IDE Board Settings (REQUIRED)
In **Tools**, configure:
- **Board:** `ESP32S3 Dev Module`
- **USB Mode:** **`USB-OTG (TinyUSB)`** *(REQUIRED — Hardware CDC will fail to compile)*
- **USB CDC On Boot:** `Disabled`
- **Flash Size:** `16MB (128Mb)`
- **PSRAM:** `OPI PSRAM`
- **Partition Scheme:** `Default 4MB with spiffs` (or `16M Flash`)

> **Re-flashing Tip:** Because the firmware intentionally disconnects the USB port while in WiFi mode (`tud_disconnect()`), your PC will not see a COM port automatically when you want to flash an update. To enter ROM bootloader mode:
> **Hold `BOOT` -> Press & release `RST` -> Release `BOOT`**, then upload normally.

---

## 3. Fanuc CNC Compatibility Notes

1. **FAT32 MicroSD Card:** Format the MicroSD card as **FAT32** (recommended size: **2GB–32GB**). Fanuc controllers do not recognize exFAT or NTFS.
2. **USB Data Cable:** Use a proper **USB-A to USB-C data cable** (not a charge-only cable).
3. **Screen Orientation:** If the display or touch is upside down, swap `SCREEN_ROTATION` in `config.h` between `1` and `3`.
