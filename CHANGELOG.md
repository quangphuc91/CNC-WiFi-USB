# Changelog

All notable changes to the **AESI — TOSHIBA CNC WiFi-to-USB Bridge** project (Freenove ESP32-S3 Display 4.0" Touch `FNK0104S`) are documented in this file.

---

## [1.0.0] - 2026-12-13

### Added
- **USB Mass Storage Class (USB MSC) over ESP32-S3 Native USB-OTG:**
  - Exposes onboard MicroSD (`SD_MMC` 4-bit) as a standard FAT32 USB flash drive (`AESI / TOSHIBA_CNC_USB`) to the TOSHIBA CNC (Fanuc controller).
  - Kept disconnected (`tud_disconnect()`) by default in WiFi Mode so the CNC machine sees no USB drive until explicitly mounted.
  - Simulates physical USB unplug -> plug-in (`tud_disconnect()` -> `tud_connect()`) on mount so Fanuc CNC controllers detect new files immediately.
  - **Auto-Eject Safety:** Uploading or deleting a file while USB is still mounted automatically ejects USB from the CNC first before writing to the SD card.
- **High-Speed Dual-Core Upload Engine (Port 81, ~500 KB/s):**
  - Dedicated raw binary streaming endpoint (`POST :81/upload`) bypassing Arduino `WebServer` multipart boundary parsing.
  - Direct BSD socket `lwip_recv()` with `TCP_NODELAY` and `SO_RCVBUF = 64 KB`.
  - **2 MB OPI PSRAM Ring Buffer** (`64 x 32 KB` slots) decoupling WiFi TCP receive (Core 1) from SD card flash writes (Core 0 `sdWriterTask`).
  - **32 KB DMA-capable Internal SRAM buffer** (`MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL`) for zero-bounce multi-block `SD_MMC` transfers.
- **Modern Offline Web Dashboard (Port 80):**
  - Built-in **Session Token Login Screen** (replaces browser HTTP Basic Auth) using random 32-char hex tokens (`esp_random()`), 4-hour sliding expiration, and Sign Out button.
  - Live telemetry cards: IP address, WiFi SSID & RSSI (dBm), MicroSD storage usage bar (`Used / Free / Total MB`), file count, free heap RAM, uptime, USB I/O activity, and session activity log.
  - Searchable **Files on MicroSD Card** table limited to ~5 visible rows with sticky header and smooth vertical scrollbar (handles 100+ files cleanly).
  - Custom confirmation modals for **Mount to CNC**, **Eject USB**, **Upload File(s)**, **Delete File**, and **Clear All** (Clear All requires re-entering the account password, verified server-side, and deletes in batches of 64 to handle hundreds of files).
- **4.0" Capacitive Touchscreen UI (`TFT_eSPI` + `FT6336U`):**
  - Branded **AESI** logo badge + **TOSHIBA CNC** header and `Developed by Phuc Tran (Felix)` credit.
  - 10-second smooth boot splash progress bar (`0% -> 100%`) while connecting to WiFi.
  - Live incremental **Upload Progress Screen** (`%`, `KB/s`, `KB / KB`) with `< 2 ms` SPI redraw overhead, followed by an **Upload Complete** screen with a **HOME** button.
  - Two-step **CONFIRM ACTION (`CANCEL` / `CONFIRM`)** touchscreen dialog with 15-second auto-cancel timeout to prevent accidental taps.
- **WiFi Resilience (Station-Only Mode):**
  - Removed fallback Access Point (AP) mode to avoid rogue WiFi networks on the shop floor.
  - Automatically detects WiFi drops, displays `STATUS: WIFI DISCONNECTED!` on the 4.0" screen, and retries reconnecting every `WIFI_RETRY_INTERVAL_MS` (10s) while keeping touchscreen USB Mount/Eject fully functional.

### Fixed
- Resolved `FT6336U` global enum collision (`TouchStatusEnum::touch`) by naming the touch instance `ft6336u`.
- Fixed long G-code filenames overflowing the Web UI file table and clipping the `Delete` button.
- Fixed upload throughput bottleneck (`~35 KB/s` TCP ZeroWindow stall -> `~500 KB/s`) by switching to bare-metal `lwip_recv()` + Dual-Core PSRAM/DMA pipeline + `WiFi.setSleep(false)`.
