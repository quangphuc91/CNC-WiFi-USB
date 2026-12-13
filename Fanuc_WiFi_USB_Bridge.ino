/*
 * ============================================================================
 * AESI - TOSHIBA CNC WIFI TO USB MASS STORAGE BRIDGE
 * Hardware: Freenove ESP32-S3 Display 4.0 inch Touch (FNK0104S)
 * ============================================================================
 * REQUIRED ARDUINO IDE SETTINGS (Tools menu):
 *   - Board           : ESP32S3 Dev Module
 *   - USB Mode        : USB-OTG (TinyUSB)      <-- REQUIRED!
 *   - USB CDC On Boot : Disabled
 *   - Flash Size      : 16MB (128Mb)
 *   - PSRAM           : OPI PSRAM
 *   - Partition Scheme: Default 4MB with spiffs (or 16M Flash)
 * ============================================================================
 */

#include <Arduino.h>

#if !SOC_USB_OTG_SUPPORTED || ARDUINO_USB_MODE
  #error "CONFIG ERROR: Select Tools -> USB Mode -> 'USB-OTG (TinyUSB)' in Arduino IDE!"
#endif

#include <WiFi.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include <SD_MMC.h>
#include <USB.h>
#include <USBMSC.h>
#include <lwip/sockets.h>
#include <esp_heap_caps.h>
#include "tusb.h"

#include "config.h"
#include "web_ui.h"

#if ENABLE_DISPLAY
  #include <TFT_eSPI.h>
  TFT_eSPI tft = TFT_eSPI();
#endif

#if ENABLE_TOUCH
  #include <FT6336U.h>
  FT6336U ft6336u(TOUCH_SDA_PIN, TOUCH_SCL_PIN, TOUCH_RST_PIN, TOUCH_INT_PIN);
#endif

// --- SYSTEM OBJECTS ---
USBMSC msc;
WebServer server(80);
WiFiServer uploadServer(81); // Dedicated raw-stream upload server for max WiFi speed (1-2+ MB/s)

// --- RUNTIME STATE ---
volatile bool g_usbMounted         = false;
volatile bool g_sdReady            = false;
volatile bool g_hostRequestedEject = false;
volatile uint32_t g_lastUsbIoMs    = 0;

bool     g_wifiConnected    = false;
uint32_t g_lastWifiRetryMs  = 0;
bool     g_isUploading      = false;
uint32_t g_fileCount        = 0;
uint32_t g_sdTotalMB        = 0;
uint32_t g_sdUsedMB         = 0;
String   g_lastFileName     = "None";
String   g_ipAddressStr     = "Disconnected";
File     g_uploadFile;

// --- SESSION AUTHENTICATION STATE (REPLACES HTTP BASIC AUTH) ---
String   g_sessionToken     = "";
uint32_t g_sessionLastUseMs = 0;
const uint32_t SESSION_TIMEOUT_MS = 4UL * 60UL * 60UL * 1000UL; // 4 hours

// Large touch button bounds on 480x320 landscape screen
const int BTN_X = 20;
const int BTN_Y = 232;
const int BTN_W = 440;
const int BTN_H = 72;

// Confirmation dialog button bounds on 480x320 screen
const int CANCEL_X = 20;
const int CANCEL_Y = 228;
const int CANCEL_W = 208;
const int CANCEL_H = 74;

const int OK_X     = 252;
const int OK_Y     = 228;
const int OK_W     = 208;
const int OK_H     = 74;

// Touchscreen confirmation & upload screen states
enum TftScreenMode {
  TFT_MODE_MAIN = 0,
  TFT_MODE_CONFIRM,
  TFT_MODE_UPLOADING,
  TFT_MODE_UPLOAD_DONE
};

TftScreenMode g_tftMode          = TFT_MODE_MAIN;
bool          g_tftConfirmMount  = true;  // true = confirm Mount to CNC, false = confirm Eject USB
uint32_t      g_tftConfirmOpenMs = 0;
const uint32_t TFT_CONFIRM_TIMEOUT_MS = 15000; // Auto-cancel after 15 seconds

// Ultra-fast Dual-Core Ring Buffer: LWIP raw recv -> 2MB PSRAM -> 32KB DMA SRAM -> SD_MMC
const size_t  UPLOAD_SLOT_SIZE   = 32768; // 32 KB per chunk (matches FAT32 cluster / SD erase block)
const uint8_t UPLOAD_SLOTS_PSRAM = 64;    // 2 MB ring buffer in OPI PSRAM
const uint8_t UPLOAD_SLOTS_SRAM  = 2;     // 64 KB fallback if PSRAM is disabled

struct UploadChunkMsg {
  uint8_t slot;
  size_t  len;
  bool    isEnd;
  bool    isAbort;
};

struct SdWriterCtx {
  File             *file;
  uint8_t         **slots;
  uint8_t          *dmaBuf;      // 32 KB DMA-capable internal SRAM buffer for zero-bounce SDMMC writes
  QueueHandle_t     freeQ;
  QueueHandle_t     writeQ;
  SemaphoreHandle_t doneSem;
  volatile bool     writeError;
};

static void sdWriterTask(void *param) {
  SdWriterCtx *ctx = (SdWriterCtx *)param;
  UploadChunkMsg msg;
  while (xQueueReceive(ctx->writeQ, &msg, portMAX_DELAY) == pdTRUE) {
    if (msg.isEnd || msg.isAbort) {
      break;
    }
    if (!ctx->writeError && msg.len > 0) {
      const uint8_t *srcPtr = ctx->slots[msg.slot];
      if (ctx->dmaBuf) {
        // Copy from PSRAM to DMA-capable internal SRAM so SDMMC transfers 32KB in one multi-block DMA burst
        memcpy(ctx->dmaBuf, srcPtr, msg.len);
        srcPtr = ctx->dmaBuf;
      }
      size_t written = ctx->file->write(srcPtr, msg.len);
      if (written != msg.len) {
        ctx->writeError = true;
      }
    }
    xQueueSend(ctx->freeQ, &msg.slot, portMAX_DELAY);
  }
  if (ctx->file && *(ctx->file)) {
    ctx->file->flush();
    ctx->file->close();
  }
  xSemaphoreGive(ctx->doneSem);
  vTaskDelete(NULL);
}

// Legacy single-buffer fallback for port 80 /api/upload
const size_t SD_WRITE_BUF_SIZE = 16384;
uint8_t      g_sdWriteBuf[SD_WRITE_BUF_SIZE];
size_t       g_sdWriteBufPos = 0;

// Live upload progress telemetry for 4.0" TFT display
uint32_t g_uploadStartMs       = 0;
uint32_t g_uploadLastDrawMs    = 0;
uint32_t g_uploadExpectedBytes = 0;
uint32_t g_uploadWrittenBytes  = 0;
float    g_uploadSpeedKBps     = 0.0f;
String   g_uploadCurrentName   = "";
int      g_uploadLastFillW     = 0;

// Forward declarations
void drawScreen();
void drawUploadProgressDynamic();
void mountUsbToCnc();
void unmountUsbFromCnc();

// ============================================================================
// 1. MICROSD CARD INITIALIZATION & STATS (SD_MMC)
// ============================================================================
bool initSdCard() {
  if (!SD_MMC.setPins(SD_MMC_CLK_PIN, SD_MMC_CMD_PIN, SD_MMC_D0_PIN,
                      SD_MMC_D1_PIN, SD_MMC_D2_PIN, SD_MMC_D3_PIN)) {
    return false;
  }
  if (!SD_MMC.begin("/sdcard", SD_ONE_BIT_MODE, false, SDMMC_FREQ_DEFAULT)) {
    return false;
  }
  if (SD_MMC.cardType() == CARD_NONE) {
    SD_MMC.end();
    return false;
  }
  g_sdTotalMB = (uint32_t)(SD_MMC.totalBytes() / (1024ULL * 1024ULL));
  if (g_sdTotalMB == 0) {
    g_sdTotalMB = (uint32_t)(SD_MMC.cardSize() / (1024ULL * 1024ULL));
  }
  g_sdUsedMB = (uint32_t)(SD_MMC.usedBytes() / (1024ULL * 1024ULL));
  return true;
}

void refreshSdStats() {
  if (!g_sdReady || g_usbMounted) return;
  g_sdTotalMB = (uint32_t)(SD_MMC.totalBytes() / (1024ULL * 1024ULL));
  if (g_sdTotalMB == 0) {
    g_sdTotalMB = (uint32_t)(SD_MMC.cardSize() / (1024ULL * 1024ULL));
  }
  g_sdUsedMB = (uint32_t)(SD_MMC.usedBytes() / (1024ULL * 1024ULL));

  File root = SD_MMC.open("/");
  if (!root || !root.isDirectory()) return;

  uint32_t cnt = 0;
  File f = root.openNextFile();
  while (f) {
    if (!f.isDirectory()) {
      String name = String(f.name());
      if (name.startsWith("/")) name = name.substring(1);
      if (!name.startsWith(".") && name != "System Volume Information") {
        cnt++;
      }
    }
    f.close();
    f = root.openNextFile();
  }
  root.close();
  g_fileCount = cnt;
}

// ============================================================================
// 2. USB MASS STORAGE CALLBACKS (DIRECT BLOCK ACCESS FOR FANUC CNC)
// ============================================================================
static int32_t onUsbRead(uint32_t lba, uint32_t offset, void *buffer, uint32_t bufsize) {
  if (!g_usbMounted || !g_sdReady) return -1;

  uint32_t secSize = SD_MMC.sectorSize();
  if (secSize == 0) return -1;

  uint32_t numSec = bufsize / secSize;
  uint8_t *dst = (uint8_t *)buffer;

  for (uint32_t i = 0; i < numSec; i++) {
    if (!SD_MMC.readRAW(dst + (i * secSize), lba + i)) {
      return -1;
    }
  }
  g_lastUsbIoMs = millis();
  return (int32_t)bufsize;
}

static int32_t onUsbWrite(uint32_t lba, uint32_t offset, uint8_t *buffer, uint32_t bufsize) {
  if (!g_usbMounted || !g_sdReady || !USB_WRITABLE) return -1;

  uint32_t secSize = SD_MMC.sectorSize();
  if (secSize == 0) return -1;

  uint32_t numSec = bufsize / secSize;
  uint8_t alignedBlk[512];

  for (uint32_t i = 0; i < numSec; i++) {
    if (secSize == 512) {
      memcpy(alignedBlk, buffer + (i * 512), 512);
      if (!SD_MMC.writeRAW(alignedBlk, lba + i)) {
        return -1;
      }
    } else {
      if (!SD_MMC.writeRAW(buffer + (i * secSize), lba + i)) {
        return -1;
      }
    }
  }
  g_lastUsbIoMs = millis();
  return (int32_t)bufsize;
}

static bool onUsbStartStop(uint8_t power_condition, bool start, bool load_eject) {
  // If the CNC host issues a safe eject command, switch back to WiFi mode
  if (load_eject && !start && g_usbMounted) {
    g_hostRequestedEject = true;
  }
  return true;
}

// ============================================================================
// 3. SWITCHING BETWEEN WIFI MODE AND CNC USB MODE
// ============================================================================
void mountUsbToCnc() {
  if (!g_sdReady || g_usbMounted || g_isUploading) return;
  g_tftMode = TFT_MODE_MAIN;

  // Close any open file and force-flush 100% of FATFS buffers to the SD card
  if (g_uploadFile) g_uploadFile.close();
  SD_MMC.end();
  delay(80);

  // Re-initialize SDMMC hardware in a clean state for raw USB block reads
  g_sdReady = initSdCard();
  if (!g_sdReady) {
    drawScreen();
    return;
  }

  g_usbMounted = true;
  msc.mediaPresent(true);

  // Simulate physical USB unplug -> plug-in so Fanuc CNC detects the new drive immediately
  tud_disconnect();
  delay(450);
  tud_connect();

  drawScreen();
}

void unmountUsbFromCnc() {
  if (!g_usbMounted) return;
  g_tftMode = TFT_MODE_MAIN;

  g_usbMounted = false;
  g_hostRequestedEject = false;

  // Report media removed and disconnect USB D+/D- lines from the CNC host
  msc.mediaPresent(false);
  delay(100);
  tud_disconnect();
  delay(200);

  // Remount SD_MMC for ESP32 so FATFS reloads a fresh directory table
  SD_MMC.end();
  delay(80);
  g_sdReady = initSdCard();
  refreshSdStats();

  drawScreen();
}

// ============================================================================
// 4. WEB SERVER & REST API (WIFI FILE MANAGEMENT)
// ============================================================================
String sanitizeFilename(String name) {
  // Strip any directory prefix sent by browser
  int slash = max(name.lastIndexOf('/'), name.lastIndexOf('\\'));
  if (slash >= 0) name = name.substring(slash + 1);
  name.trim();
  if (name.length() == 0) name = "O0001.nc";
  if (!name.startsWith("/")) name = "/" + name;
  return name;
}

String jsonEscape(const String &s) {
  String out;
  out.reserve(s.length() + 8);
  for (size_t i = 0; i < s.length(); i++) {
    char c = s[i];
    if (c == '"') out += "\\\"";
    else if (c == '\\') out += "\\\\";
    else out += c;
  }
  return out;
}

// Minimal JSON string field extractor (avoids external ArduinoJson dependency)
String extractJsonString(const String &body, const char *key) {
  String pattern = String("\"") + key + "\"";
  int keyPos = body.indexOf(pattern);
  if (keyPos < 0) return "";
  int colonPos = body.indexOf(':', keyPos + pattern.length());
  if (colonPos < 0) return "";
  int startQuote = body.indexOf('"', colonPos + 1);
  if (startQuote < 0) return "";

  String val;
  for (int i = startQuote + 1; i < (int)body.length(); i++) {
    char c = body[i];
    if (c == '\\' && i + 1 < (int)body.length()) {
      val += body[++i];
    } else if (c == '"') {
      break;
    } else {
      val += c;
    }
  }
  return val;
}

String generateSessionToken() {
  char buf[33];
  snprintf(buf, sizeof(buf), "%08x%08x%08x%08x",
           (unsigned int)esp_random(), (unsigned int)esp_random(),
           (unsigned int)esp_random(), (unsigned int)esp_random());
  return String(buf);
}

String extractCookieToken(const String &cookieHeader) {
  int pos = cookieHeader.indexOf("CNC_SID=");
  if (pos < 0) return "";
  int start = pos + 8;
  int end = cookieHeader.indexOf(';', start);
  String tok = (end < 0) ? cookieHeader.substring(start) : cookieHeader.substring(start, end);
  tok.trim();
  return tok;
}

bool isWebAuthorized() {
#if WEB_AUTH_ENABLED
  if (g_sessionToken.length() == 0) return false;
  if ((millis() - g_sessionLastUseMs) > SESSION_TIMEOUT_MS) {
    g_sessionToken = "";
    return false;
  }

  String tok = server.header("X-Auth-Token");
  tok.trim();
  if (tok.length() == 0 && server.hasHeader("Cookie")) {
    tok = extractCookieToken(server.header("Cookie"));
  }
  if (tok.length() == 0 && server.hasArg("token")) {
    tok = server.arg("token");
  }

  if (tok.length() > 0 && tok == g_sessionToken) {
    g_sessionLastUseMs = millis();
    return true;
  }
  return false;
#else
  return true;
#endif
}

bool requireWebAuth() {
  if (!isWebAuthorized()) {
    server.send(401, "application/json", "{\"ok\":false,\"message\":\"Unauthorized\"}");
    return false;
  }
  return true;
}

String urlDecode(const String &src) {
  String out;
  out.reserve(src.length());
  for (size_t i = 0; i < src.length(); i++) {
    char c = src[i];
    if (c == '+') {
      out += ' ';
    } else if (c == '%' && i + 2 < src.length()) {
      auto hexVal = [](char h) -> int {
        if (h >= '0' && h <= '9') return h - '0';
        if (h >= 'a' && h <= 'f') return h - 'a' + 10;
        if (h >= 'A' && h <= 'F') return h - 'A' + 10;
        return -1;
      };
      int hi = hexVal(src[i + 1]);
      int lo = hexVal(src[i + 2]);
      if (hi >= 0 && lo >= 0) {
        out += (char)((hi << 4) | lo);
        i += 2;
      } else {
        out += c;
      }
    } else {
      out += c;
    }
  }
  return out;
}

String getQueryParam(const String &query, const char *key) {
  String prefix = String(key) + "=";
  int start = 0;
  while (start < (int)query.length()) {
    int amp = query.indexOf('&', start);
    String pair = (amp < 0) ? query.substring(start) : query.substring(start, amp);
    if (pair.startsWith(prefix)) {
      return urlDecode(pair.substring(prefix.length()));
    }
    if (amp < 0) break;
    start = amp + 1;
  }
  return "";
}

void sendCorsResponse(WiFiClient &client, int code, const char *statusText, const String &body) {
  client.print("HTTP/1.1 ");
  client.print(code);
  client.print(" ");
  client.print(statusText);
  client.print("\r\n");
  client.print("Access-Control-Allow-Origin: *\r\n");
  client.print("Access-Control-Allow-Methods: POST, OPTIONS\r\n");
  client.print("Access-Control-Allow-Headers: Content-Type, X-Auth-Token\r\n");
  client.print("Content-Type: application/json\r\n");
  client.print("Content-Length: ");
  client.print(body.length());
  client.print("\r\nConnection: close\r\n\r\n");
  client.print(body);
  client.flush();
}

// Ultra-fast raw binary upload handler on port 81 using direct LWIP socket recv + 2MB PSRAM + 32KB DMA SRAM
void handleFastUploadServer() {
  WiFiClient client = uploadServer.available();
  if (!client) return;

  int fd = client.fd();
  if (fd < 0) {
    client.stop();
    return;
  }

  // Tune TCP socket for maximum receive throughput
  int nodelay = 1;
  lwip_setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &nodelay, sizeof(nodelay));
  int rcvBuf = 65536;
  lwip_setsockopt(fd, SOL_SOCKET, SO_RCVBUF, &rcvBuf, sizeof(rcvBuf));
  struct timeval tv;
  tv.tv_sec = 8;
  tv.tv_usec = 0;
  lwip_setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

  // 1. Read raw HTTP headers directly via lwip_recv (zero WiFiClient rxBuffer overhead)
  char hdrBuf[2048];
  int hdrLen = 0;
  int bodyOffset = -1;
  while (hdrLen < (int)sizeof(hdrBuf) - 1) {
    int n = lwip_recv(fd, hdrBuf + hdrLen, sizeof(hdrBuf) - 1 - hdrLen, 0);
    if (n <= 0) {
      client.stop();
      return;
    }
    hdrLen += n;
    hdrBuf[hdrLen] = '\0';
    char *sep = strstr(hdrBuf, "\r\n\r\n");
    if (sep) {
      bodyOffset = (int)(sep - hdrBuf) + 4;
      break;
    }
  }
  if (bodyOffset < 0) {
    client.stop();
    return;
  }

  // Parse request line & headers from hdrBuf[0..bodyOffset)
  String hdrStr = String(hdrBuf).substring(0, bodyOffset);
  int eol = hdrStr.indexOf('\n');
  String reqLine = (eol > 0) ? hdrStr.substring(0, eol) : hdrStr;
  reqLine.trim();

  int sp1 = reqLine.indexOf(' ');
  int sp2 = reqLine.indexOf(' ', sp1 + 1);
  if (sp1 < 0 || sp2 < 0) {
    client.stop();
    return;
  }
  String method = reqLine.substring(0, sp1);
  String target = reqLine.substring(sp1 + 1, sp2);

  uint32_t contentLength = 0;
  String headerToken = "";
  int pos = eol + 1;
  while (pos < (int)hdrStr.length()) {
    int nextEol = hdrStr.indexOf('\n', pos);
    if (nextEol < 0) break;
    String line = hdrStr.substring(pos, nextEol);
    line.trim();
    pos = nextEol + 1;
    if (line.length() == 0) break;
    String lower = line;
    lower.toLowerCase();
    if (lower.startsWith("content-length:")) {
      contentLength = (uint32_t)line.substring(15).toInt();
    } else if (lower.startsWith("x-auth-token:")) {
      headerToken = line.substring(13);
      headerToken.trim();
    }
  }

  // Handle CORS preflight
  if (method == "OPTIONS") {
    sendCorsResponse(client, 204, "No Content", "");
    client.stop();
    return;
  }

  if (method != "POST") {
    sendCorsResponse(client, 405, "Method Not Allowed", "{\"ok\":false,\"message\":\"Use POST\"}");
    client.stop();
    return;
  }

  // Parse query parameters: /upload?name=...&size=...&token=...
  int qPos = target.indexOf('?');
  String query = (qPos >= 0) ? target.substring(qPos + 1) : "";
  String rawName = getQueryParam(query, "name");
  String queryToken = getQueryParam(query, "token");
  String sizeParam = getQueryParam(query, "size");
  uint32_t expectedBytes = (sizeParam.length() > 0) ? (uint32_t)sizeParam.toInt() : contentLength;
  if (contentLength == 0) contentLength = expectedBytes;

  // Verify session token
#if WEB_AUTH_ENABLED
  String tok = headerToken.length() > 0 ? headerToken : queryToken;
  if (g_sessionToken.length() == 0 || tok != g_sessionToken || (millis() - g_sessionLastUseMs) > SESSION_TIMEOUT_MS) {
    sendCorsResponse(client, 401, "Unauthorized", "{\"ok\":false,\"message\":\"Unauthorized\"}");
    client.stop();
    return;
  }
  g_sessionLastUseMs = millis();
#endif

  // Auto-eject USB from CNC if still mounted
  if (g_usbMounted) {
    unmountUsbFromCnc();
  }
  if (!g_sdReady) {
    sendCorsResponse(client, 500, "Internal Server Error", "{\"ok\":false,\"message\":\"SD card not ready\"}");
    client.stop();
    return;
  }

  String path = sanitizeFilename(rawName);
  if (SD_MMC.exists(path)) {
    SD_MMC.remove(path);
  }
  File file = SD_MMC.open(path, FILE_WRITE);
  if (!file) {
    sendCorsResponse(client, 500, "Internal Server Error", "{\"ok\":false,\"message\":\"Failed to open SD file\"}");
    client.stop();
    return;
  }

  // Initialize live TFT upload progress screen
  g_isUploading         = true;
  g_lastFileName        = path.substring(1);
  g_uploadCurrentName   = g_lastFileName;
  g_uploadExpectedBytes = expectedBytes;
  g_uploadWrittenBytes  = 0;
  g_uploadSpeedKBps     = 0.0f;
  g_uploadStartMs       = millis();
  g_uploadLastDrawMs    = 0;
  g_tftMode             = TFT_MODE_UPLOADING;
  drawScreen();

  // 2. Allocate 2 MB PSRAM ring buffer + 32 KB DMA-capable internal SRAM buffer for SDMMC
  uint8_t numSlots = UPLOAD_SLOTS_PSRAM;
  uint8_t *ringMem = (uint8_t *)ps_malloc((size_t)numSlots * UPLOAD_SLOT_SIZE);
  if (!ringMem) {
    numSlots = UPLOAD_SLOTS_SRAM;
    ringMem = (uint8_t *)malloc((size_t)numSlots * UPLOAD_SLOT_SIZE);
  }
  uint8_t *dmaBuf = (uint8_t *)heap_caps_malloc(UPLOAD_SLOT_SIZE, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);

  uint32_t remaining = contentLength;
  bool aborted = false;

  // Leftover body bytes that arrived in the same packet as HTTP headers
  int extraLen = hdrLen - bodyOffset;
  if (extraLen < 0) extraLen = 0;
  if ((uint32_t)extraLen > remaining) extraLen = (int)remaining;

  if (ringMem) {
    uint8_t *slotPtrs[UPLOAD_SLOTS_PSRAM];
    QueueHandle_t freeQ  = xQueueCreate(numSlots, sizeof(uint8_t));
    QueueHandle_t writeQ = xQueueCreate(numSlots + 2, sizeof(UploadChunkMsg));
    SemaphoreHandle_t doneSem = xSemaphoreCreateBinary();

    for (uint8_t i = 0; i < numSlots; i++) {
      slotPtrs[i] = ringMem + ((size_t)i * UPLOAD_SLOT_SIZE);
      xQueueSend(freeQ, &i, 0);
    }

    SdWriterCtx ctx = { &file, slotPtrs, dmaBuf, freeQ, writeQ, doneSem, false };
    xTaskCreatePinnedToCore(sdWriterTask, "sdWriter", 6144, &ctx, 1, NULL, 0);

    uint8_t curSlot = 0;
    size_t  curPos  = 0;
    bool    hasSlot = (xQueueReceive(freeQ, &curSlot, portMAX_DELAY) == pdTRUE);

    // Seed any body bytes already read with the HTTP headers
    if (extraLen > 0 && hasSlot) {
      memcpy(slotPtrs[curSlot], hdrBuf + bodyOffset, extraLen);
      curPos = (size_t)extraLen;
      g_uploadWrittenBytes += (uint32_t)extraLen;
      remaining -= (uint32_t)extraLen;
      if (remaining == 0) {
        UploadChunkMsg msg = { curSlot, curPos, false, false };
        xQueueSend(writeQ, &msg, portMAX_DELAY);
        curPos = 0;
        hasSlot = false;
      }
    }

    // 3. Direct blocking lwip_recv loop (zero polling delay, max TCP throughput)
    while (remaining > 0 && hasSlot) {
      size_t space = UPLOAD_SLOT_SIZE - curPos;
      size_t toRead = (remaining < space) ? remaining : space;

      int got = lwip_recv(fd, slotPtrs[curSlot] + curPos, toRead, 0);
      if (got > 0) {
        curPos += (size_t)got;
        g_uploadWrittenBytes += (uint32_t)got;
        remaining -= (uint32_t)got;

        if (curPos == UPLOAD_SLOT_SIZE || remaining == 0) {
          UploadChunkMsg msg = { curSlot, curPos, false, false };
          xQueueSend(writeQ, &msg, portMAX_DELAY);
          curPos = 0;
          if (remaining > 0) {
            hasSlot = (xQueueReceive(freeQ, &curSlot, pdMS_TO_TICKS(15000)) == pdTRUE);
            if (!hasSlot || ctx.writeError) {
              aborted = true;
              break;
            }
          } else {
            hasSlot = false;
          }
        }

        uint32_t now = millis();
        if (now - g_uploadLastDrawMs >= 750) {
          uint32_t elapsed = now - g_uploadStartMs;
          if (elapsed > 0) {
            g_uploadSpeedKBps = ((float)g_uploadWrittenBytes / 1024.0f) / ((float)elapsed / 1000.0f);
          }
          g_uploadLastDrawMs = now;
          drawUploadProgressDynamic();
        }
      } else {
        aborted = true;
        break;
      }
    }

    // Wait for background SD writer task to finish flushing all queued blocks
    UploadChunkMsg endMsg = { 0, 0, !aborted, aborted };
    xQueueSend(writeQ, &endMsg, portMAX_DELAY);
    xSemaphoreTake(doneSem, portMAX_DELAY);
    if (ctx.writeError) aborted = true;

    vQueueDelete(freeQ);
    vQueueDelete(writeQ);
    vSemaphoreDelete(doneSem);
    free(ringMem);
    if (dmaBuf) free(dmaBuf);
  } else {
    if (dmaBuf) free(dmaBuf);
    file.close();
    aborted = true;
  }

  g_isUploading = false;

  uint32_t elapsed = millis() - g_uploadStartMs;
  if (elapsed > 0) {
    g_uploadSpeedKBps = ((float)g_uploadWrittenBytes / 1024.0f) / ((float)elapsed / 1000.0f);
  }

  if (aborted) {
    SD_MMC.remove(path);
    g_tftMode = TFT_MODE_MAIN;
    drawScreen();
    sendCorsResponse(client, 499, "Client Closed Request", "{\"ok\":false,\"message\":\"Upload aborted\"}");
  } else {
    refreshSdStats();
    g_tftMode = TFT_MODE_UPLOAD_DONE;
    drawScreen();
    sendCorsResponse(client, 200, "OK", "{\"ok\":true}");
  }
  client.stop();
}

void setupWebServer() {
  // Collect custom auth headers before starting server
  const char *headerKeys[] = {"Cookie", "X-Auth-Token"};
  server.collectHeaders(headerKeys, 2);

  // Serve main Web UI (shows built-in login screen when unauthenticated)
  server.on("/", HTTP_GET, []() {
    server.send_P(200, "text/html", INDEX_HTML);
  });

  // Check current session state
  server.on("/api/auth/check", HTTP_GET, []() {
    String json = "{";
    json += "\"auth_enabled\":" + String(WEB_AUTH_ENABLED ? "true" : "false") + ",";
    json += "\"authenticated\":" + String(isWebAuthorized() ? "true" : "false");
    json += "}";
    server.send(200, "application/json", json);
  });

  // Session login endpoint
  server.on("/api/login", HTTP_POST, []() {
#if WEB_AUTH_ENABLED
    String body = server.arg("plain");
    String user = extractJsonString(body, "username");
    String pass = extractJsonString(body, "password");

    if (user == String(WEB_AUTH_USER) && pass == String(WEB_AUTH_PASS)) {
      g_sessionToken = generateSessionToken();
      g_sessionLastUseMs = millis();
      server.sendHeader("Set-Cookie", "CNC_SID=" + g_sessionToken + "; Path=/; SameSite=Lax");
      server.send(200, "application/json", "{\"ok\":true,\"token\":\"" + g_sessionToken + "\"}");
    } else {
      server.send(401, "application/json", "{\"ok\":false,\"message\":\"Invalid username or password.\"}");
    }
#else
    server.send(200, "application/json", "{\"ok\":true,\"token\":\"\"}");
#endif
  });

  // Session logout endpoint
  server.on("/api/logout", HTTP_POST, []() {
    g_sessionToken = "";
    server.sendHeader("Set-Cookie", "CNC_SID=; Path=/; Max-Age=0; SameSite=Lax");
    server.send(200, "application/json", "{\"ok\":true}");
  });

  // System status & rich telemetry endpoint
  server.on("/api/status", HTTP_GET, []() {
    if (!requireWebAuth()) return;
    int32_t usbIoAgo = (g_lastUsbIoMs > 0) ? (int32_t)((millis() - g_lastUsbIoMs) / 1000UL) : -1;
    String ssidStr = WiFi.SSID();
    if (ssidStr.length() == 0) ssidStr = String(WIFI_SSID);

    String json = "{";
    json += "\"usb_mounted\":" + String(g_usbMounted ? "true" : "false") + ",";
    json += "\"sd_ok\":" + String(g_sdReady ? "true" : "false") + ",";
    json += "\"file_count\":" + String(g_fileCount) + ",";
    json += "\"sd_total_mb\":" + String(g_sdTotalMB) + ",";
    json += "\"sd_used_mb\":" + String(g_sdUsedMB) + ",";
    json += "\"ip\":\"" + g_ipAddressStr + "\",";
    json += "\"hostname\":\"" + String(MDNS_HOSTNAME) + "\",";
    json += "\"wifi_mode\":\"STA\",";
    json += "\"ssid\":\"" + jsonEscape(ssidStr) + "\",";
    json += "\"rssi\":" + String(g_wifiConnected ? WiFi.RSSI() : 0) + ",";
    json += "\"uptime_sec\":" + String((unsigned long)(millis() / 1000UL)) + ",";
    json += "\"free_heap\":" + String((unsigned long)ESP.getFreeHeap()) + ",";
    json += "\"usb_io_ago_sec\":" + String(usbIoAgo) + ",";
    json += "\"last_file\":\"" + jsonEscape(g_lastFileName) + "\"";
    json += "}";
    server.send(200, "application/json", json);
  });

  // List files on MicroSD root directory
  server.on("/api/files", HTTP_GET, []() {
    if (!requireWebAuth()) return;
    if (!g_sdReady || g_usbMounted) {
      server.send(200, "application/json", "[]");
      return;
    }
    File root = SD_MMC.open("/");
    if (!root || !root.isDirectory()) {
      server.send(500, "application/json", "[]");
      return;
    }

    String json = "[";
    bool first = true;
    uint32_t cnt = 0;
    File f = root.openNextFile();
    while (f) {
      if (!f.isDirectory()) {
        String fname = String(f.name());
        if (fname.startsWith("/")) fname = fname.substring(1);
        if (!fname.startsWith(".") && fname != "System Volume Information") {
          if (!first) json += ",";
          json += "{\"name\":\"" + jsonEscape(fname) + "\",\"size\":" + String((unsigned long)f.size()) + "}";
          first = false;
          cnt++;
        }
      }
      f.close();
      f = root.openNextFile();
    }
    root.close();
    g_fileCount = cnt;
    json += "]";
    server.send(200, "application/json", json);
  });

  // Upload G-code file to MicroSD (auto-ejects USB from CNC if still mounted!)
  server.on("/api/upload", HTTP_POST,
    []() {
      if (!requireWebAuth()) return;
      if (!g_sdReady) {
        server.send(500, "text/plain", "SD card not ready!");
        return;
      }
      refreshSdStats();
      g_tftMode = TFT_MODE_UPLOAD_DONE;
      drawScreen();
      server.send(200, "application/json", "{\"ok\":true}");
    },
    []() {
      if (!isWebAuthorized()) return;
      HTTPUpload &upload = server.upload();

      if (upload.status == UPLOAD_FILE_START) {
        // Safety auto-eject: if user forgot to eject USB from CNC, eject it before writing
        if (g_usbMounted) {
          unmountUsbFromCnc();
        }
        if (!g_sdReady) return;

        g_isUploading = true;
        g_sdWriteBufPos = 0;
        String path = sanitizeFilename(upload.filename);
        if (SD_MMC.exists(path)) {
          SD_MMC.remove(path);
        }
        g_uploadFile = SD_MMC.open(path, FILE_WRITE);
        g_lastFileName = path.substring(1);

        // Initialize live upload progress telemetry for TFT display
        g_uploadCurrentName   = g_lastFileName;
        g_uploadExpectedBytes = server.hasArg("size") ? (uint32_t)server.arg("size").toInt() : 0;
        g_uploadWrittenBytes  = 0;
        g_uploadSpeedKBps     = 0.0f;
        g_uploadStartMs       = millis();
        g_uploadLastDrawMs    = 0;
        g_tftMode             = TFT_MODE_UPLOADING;
        drawScreen();
      } else if (upload.status == UPLOAD_FILE_WRITE) {
        if (g_uploadFile) {
          // Buffer incoming chunks into 32KB blocks before writing to SD_MMC
          const uint8_t *src = upload.buf;
          size_t rem = upload.currentSize;
          while (rem > 0) {
            size_t space = SD_WRITE_BUF_SIZE - g_sdWriteBufPos;
            size_t toCopy = (rem < space) ? rem : space;
            memcpy(g_sdWriteBuf + g_sdWriteBufPos, src, toCopy);
            g_sdWriteBufPos += toCopy;
            src += toCopy;
            rem -= toCopy;
            if (g_sdWriteBufPos == SD_WRITE_BUF_SIZE) {
              g_uploadFile.write(g_sdWriteBuf, SD_WRITE_BUF_SIZE);
              g_sdWriteBufPos = 0;
            }
          }
          g_uploadWrittenBytes += upload.currentSize;

          // Update TFT every 400ms to avoid stalling WiFi TCP receive
          uint32_t now = millis();
          if (now - g_uploadLastDrawMs >= 400) {
            uint32_t elapsed = now - g_uploadStartMs;
            if (elapsed > 0) {
              g_uploadSpeedKBps = ((float)g_uploadWrittenBytes / 1024.0f) / ((float)elapsed / 1000.0f);
            }
            g_uploadLastDrawMs = now;
            drawUploadProgressDynamic();
          }
        }
      } else if (upload.status == UPLOAD_FILE_END) {
        if (g_uploadFile) {
          if (g_sdWriteBufPos > 0) {
            g_uploadFile.write(g_sdWriteBuf, g_sdWriteBufPos);
            g_sdWriteBufPos = 0;
          }
          g_uploadFile.flush();
          g_uploadFile.close();
        }
        uint32_t elapsed = millis() - g_uploadStartMs;
        if (elapsed > 0) {
          g_uploadSpeedKBps = ((float)g_uploadWrittenBytes / 1024.0f) / ((float)elapsed / 1000.0f);
        }
        g_isUploading = false;
      } else if (upload.status == UPLOAD_FILE_ABORTED) {
        g_sdWriteBufPos = 0;
        if (g_uploadFile) {
          g_uploadFile.close();
        }
        g_isUploading = false;
        g_tftMode = TFT_MODE_MAIN;
        drawScreen();
      }
    }
  );

  // Download file back to PC
  server.on("/api/download", HTTP_GET, []() {
    if (!requireWebAuth()) return;
    if (g_usbMounted || !g_sdReady || !server.hasArg("name")) {
      server.send(400, "text/plain", "Bad request");
      return;
    }
    String path = sanitizeFilename(server.arg("name"));
    if (!SD_MMC.exists(path)) {
      server.send(404, "text/plain", "File not found");
      return;
    }
    File f = SD_MMC.open(path, FILE_READ);
    server.sendHeader("Content-Disposition", "attachment; filename=\"" + path.substring(1) + "\"");
    server.streamFile(f, "application/octet-stream");
    f.close();
  });

  // Delete a single file (auto-ejects USB if mounted)
  server.on("/api/delete", HTTP_DELETE, []() {
    if (!requireWebAuth()) return;
    if (!server.hasArg("name")) {
      server.send(400, "application/json", "{\"ok\":false,\"message\":\"Missing filename\"}");
      return;
    }
    if (g_usbMounted) unmountUsbFromCnc();
    if (!g_sdReady) {
      server.send(500, "application/json", "{\"ok\":false,\"message\":\"SD card not ready\"}");
      return;
    }
    String path = sanitizeFilename(server.arg("name"));
    if (SD_MMC.exists(path) && SD_MMC.remove(path)) {
      refreshSdStats();
      drawScreen();
      server.send(200, "application/json", "{\"ok\":true,\"message\":\"Deleted " + jsonEscape(path.substring(1)) + "\"}");
    } else {
      server.send(404, "application/json", "{\"ok\":false,\"message\":\"File not found\"}");
    }
  });

  // Delete all files in SD root folder (requires password re-entry + auto-ejects USB)
  server.on("/api/clear", HTTP_POST, []() {
    if (!requireWebAuth()) return;
#if WEB_AUTH_ENABLED
    String body = server.arg("plain");
    String pass = extractJsonString(body, "password");
    if (pass != String(WEB_AUTH_PASS)) {
      server.send(403, "application/json", "{\"ok\":false,\"message\":\"Incorrect password! Clear cancelled.\"}");
      return;
    }
#endif
    if (g_usbMounted) unmountUsbFromCnc();
    if (!g_sdReady) {
      server.send(500, "application/json", "{\"ok\":false,\"message\":\"SD card not ready\"}");
      return;
    }
    // Delete files in batches of 64 so cards with hundreds of files are fully cleared
    while (true) {
      File root = SD_MMC.open("/");
      if (!root || !root.isDirectory()) break;
      String toDelete[64];
      int count = 0;
      File f = root.openNextFile();
      while (f && count < 64) {
        if (!f.isDirectory()) {
          String n = String(f.name());
          if (!n.startsWith("/")) n = "/" + n;
          if (!n.startsWith("/.") && n != "/System Volume Information") {
            toDelete[count++] = n;
          }
        }
        f.close();
        f = root.openNextFile();
      }
      root.close();
      if (count == 0) break;
      for (int i = 0; i < count; i++) {
        SD_MMC.remove(toDelete[i]);
      }
    }
    g_lastFileName = "None";
    refreshSdStats();
    drawScreen();
    server.send(200, "application/json", "{\"ok\":true,\"message\":\"All files cleared\"}");
  });

  // Mount SD card as USB drive to TOSHIBA CNC
  server.on("/api/usb/mount", HTTP_POST, []() {
    if (!requireWebAuth()) return;
    if (!g_sdReady) {
      server.send(500, "application/json", "{\"ok\":false,\"message\":\"Error: MicroSD card not detected!\"}");
      return;
    }
    mountUsbToCnc();
    server.send(200, "application/json", "{\"ok\":true,\"message\":\"USB mounted! Read your program on the TOSHIBA CNC.\"}");
  });

  // Eject USB drive from TOSHIBA CNC and return to WiFi mode
  server.on("/api/usb/unmount", HTTP_POST, []() {
    if (!requireWebAuth()) return;
    unmountUsbFromCnc();
    server.send(200, "application/json", "{\"ok\":true,\"message\":\"USB ejected from TOSHIBA CNC. Ready for WiFi upload.\"}");
  });

  server.begin();
  uploadServer.begin();
  uploadServer.setNoDelay(true);
}

// ============================================================================
// 5. 4.0" TFT DISPLAY & CAPACITIVE TOUCH UI (TFT_eSPI + FT6336U)
// ============================================================================
// Ultra-fast incremental redraw of progress bar (< 2ms SPI time, zero flicker, zero WiFi impact)
void drawUploadProgressDynamic() {
#if ENABLE_DISPLAY
  if (g_tftMode != TFT_MODE_UPLOADING) return;

  int pct = 0;
  if (g_uploadExpectedBytes > 0) {
    pct = (int)((100ULL * g_uploadWrittenBytes) / g_uploadExpectedBytes);
    if (pct > 100) pct = 100;
  }

  // Only draw the newly added slice of the progress bar (instead of redrawing all 396x28 pixels!)
  const int barX = 42, barY = 166, barW = 396, barH = 28;
  int fillW = (g_uploadExpectedBytes > 0) ? ((barW * pct) / 100) : (barW / 2);
  if (fillW > g_uploadLastFillW) {
    tft.fillRect(barX + g_uploadLastFillW, barY, fillW - g_uploadLastFillW, barH, TFT_CYAN);
    g_uploadLastFillW = fillW;
  }

  // Use TFT_eSPI setTextPadding to overwrite text in-place without a large fillRect
  tft.setTextDatum(MC_DATUM);
  tft.setTextPadding(320);
  tft.setTextColor(TFT_WHITE, 0x10A2);
  String pctStr = (g_uploadExpectedBytes > 0)
    ? (String(pct) + "%   |   " + String(g_uploadSpeedKBps, 0) + " KB/s")
    : (String(g_uploadSpeedKBps, 0) + " KB/s");
  tft.drawString(pctStr, SCREEN_WIDTH / 2, 228, 4);

  tft.setTextPadding(260);
  tft.setTextColor(TFT_LIGHTGREY, 0x10A2);
  String bytesStr = String((float)g_uploadWrittenBytes / 1024.0f, 0) + " KB";
  if (g_uploadExpectedBytes > 0) {
    bytesStr += " / " + String((float)g_uploadExpectedBytes / 1024.0f, 0) + " KB";
  }
  tft.drawString(bytesStr, SCREEN_WIDTH / 2, 258, 2);
  tft.setTextPadding(0);
#endif
}

void drawScreen() {
#if ENABLE_DISPLAY
  tft.fillScreen(TFT_BLACK);

  // --- Screen 1: Live Upload Progress ---
  if (g_tftMode == TFT_MODE_UPLOADING) {
    tft.fillRect(0, 0, SCREEN_WIDTH, 48, 0x1234);
    tft.setTextColor(TFT_WHITE, 0x1234);
    tft.setTextDatum(MC_DATUM);
    tft.drawString("UPLOADING G-CODE FILE...", SCREEN_WIDTH / 2, 24, 4);

    tft.drawRoundRect(16, 60, 448, 240, 10, TFT_CYAN);
    tft.fillRoundRect(18, 62, 444, 236, 8, 0x10A2);

    tft.setTextColor(TFT_YELLOW, 0x10A2);
    tft.drawString("Receiving via WiFi - Please wait", SCREEN_WIDTH / 2, 92, 2);

    String dispName = g_uploadCurrentName;
    if (dispName.length() > 30) dispName = dispName.substring(0, 27) + "...";
    tft.setTextColor(TFT_WHITE, 0x10A2);
    tft.drawString(dispName, SCREEN_WIDTH / 2, 126, 4);

    // Progress bar outer frame & dark background drawn once
    tft.drawRect(40, 164, 400, 32, TFT_WHITE);
    tft.fillRect(42, 166, 396, 28, 0x0841);
    g_uploadLastFillW = 0;
    drawUploadProgressDynamic();
    return;
  }

  // --- Screen 2: Upload Complete with HOME Button ---
  if (g_tftMode == TFT_MODE_UPLOAD_DONE) {
    tft.fillRect(0, 0, SCREEN_WIDTH, 48, 0x0480);
    tft.setTextColor(TFT_WHITE, 0x0480);
    tft.setTextDatum(MC_DATUM);
    tft.drawString("UPLOAD COMPLETE!", SCREEN_WIDTH / 2, 24, 4);

    tft.drawRoundRect(16, 60, 448, 156, 10, TFT_GREEN);
    tft.fillRoundRect(18, 62, 444, 152, 8, 0x10A2);

    String dispName = g_uploadCurrentName;
    if (dispName.length() > 30) dispName = dispName.substring(0, 27) + "...";
    tft.setTextColor(TFT_GREEN, 0x10A2);
    tft.drawString("File saved to MicroSD card!", SCREEN_WIDTH / 2, 88, 4);

    tft.setTextColor(TFT_WHITE, 0x10A2);
    tft.drawString("File: " + dispName, SCREEN_WIDTH / 2, 128, 2);

    String statStr = "Size: " + String((float)g_uploadWrittenBytes / 1024.0f, 1) + " KB  |  Speed: " + String(g_uploadSpeedKBps, 1) + " KB/s";
    tft.setTextColor(TFT_YELLOW, 0x10A2);
    tft.drawString(statStr, SCREEN_WIDTH / 2, 156, 2);

    tft.setTextColor(TFT_LIGHTGREY, 0x10A2);
    tft.drawString("Tap HOME to return and Mount USB to TOSHIBA.", SCREEN_WIDTH / 2, 186, 2);

    // Bottom HOME button
    tft.fillRoundRect(BTN_X, BTN_Y, BTN_W, BTN_H, 12, 0x1A9F);
    tft.drawRoundRect(BTN_X, BTN_Y, BTN_W, BTN_H, 12, TFT_WHITE);
    tft.setTextColor(TFT_WHITE, 0x1A9F);
    tft.drawString("HOME", BTN_X + BTN_W / 2, BTN_Y + BTN_H / 2, 4);
    return;
  }

  // --- Screen 3: Confirmation Dialog Overlay on 4.0" Touchscreen ---
  if (g_tftMode == TFT_MODE_CONFIRM) {
    uint16_t hdrCol = g_tftConfirmMount ? 0x0480 : 0xB800; // Green for Mount, Red for Eject
    tft.fillRect(0, 0, SCREEN_WIDTH, 48, hdrCol);
    tft.setTextColor(TFT_WHITE, hdrCol);
    tft.setTextDatum(MC_DATUM);
    tft.drawString("CONFIRM ACTION", SCREEN_WIDTH / 2, 24, 4);

    // Dialog body card
    tft.drawRoundRect(16, 60, 448, 152, 10, g_tftConfirmMount ? TFT_GREEN : TFT_ORANGE);
    tft.fillRoundRect(18, 62, 444, 148, 8, 0x10A2);

    tft.setTextDatum(MC_DATUM);
    if (g_tftConfirmMount) {
      tft.setTextColor(TFT_GREEN, 0x10A2);
      tft.drawString("MOUNT MICROSD TO TOSHIBA CNC?", SCREEN_WIDTH / 2, 96, 4);
      tft.setTextColor(TFT_WHITE, 0x10A2);
      tft.drawString("SD card will appear as a USB drive on CNC.", SCREEN_WIDTH / 2, 138, 2);
      tft.setTextColor(TFT_YELLOW, 0x10A2);
      tft.drawString("Files on SD: " + String(g_fileCount) + "  |  Last: " + g_lastFileName.substring(0, 22), SCREEN_WIDTH / 2, 168, 2);
    } else {
      tft.setTextColor(TFT_ORANGE, 0x10A2);
      tft.drawString("EJECT USB FROM TOSHIBA CNC?", SCREEN_WIDTH / 2, 96, 4);
      tft.setTextColor(TFT_WHITE, 0x10A2);
      tft.drawString("Make sure the TOSHIBA CNC has finished", SCREEN_WIDTH / 2, 136, 2);
      tft.drawString("reading/copying before disconnecting!", SCREEN_WIDTH / 2, 162, 2);
    }

    // Left button: CANCEL
    tft.fillRoundRect(CANCEL_X, CANCEL_Y, CANCEL_W, CANCEL_H, 12, 0x4208);
    tft.drawRoundRect(CANCEL_X, CANCEL_Y, CANCEL_W, CANCEL_H, 12, TFT_LIGHTGREY);
    tft.setTextColor(TFT_WHITE, 0x4208);
    tft.drawString("CANCEL", CANCEL_X + CANCEL_W / 2, CANCEL_Y + CANCEL_H / 2, 4);

    // Right button: CONFIRM
    uint16_t okCol = g_tftConfirmMount ? 0x0540 : TFT_RED;
    tft.fillRoundRect(OK_X, OK_Y, OK_W, OK_H, 12, okCol);
    tft.drawRoundRect(OK_X, OK_Y, OK_W, OK_H, 12, TFT_WHITE);
    tft.setTextColor(TFT_WHITE, okCol);
    tft.drawString("CONFIRM", OK_X + OK_W / 2, OK_Y + OK_H / 2, 4);
    return;
  }

  // --- Top Header Bar with AESI Logo Badge ---
  uint16_t headerCol = g_usbMounted ? 0xC200 : 0x1234; // Dark orange when USB active, dark blue in WiFi mode
  tft.fillRect(0, 0, SCREEN_WIDTH, 44, headerCol);
  tft.fillRoundRect(10, 6, 86, 32, 6, 0x05BF); // Bright blue AESI badge
  tft.drawRoundRect(10, 6, 86, 32, 6, TFT_WHITE);
  tft.setTextColor(TFT_WHITE, 0x05BF);
  tft.setTextDatum(MC_DATUM);
  tft.drawString("AESI", 53, 22, 4);

  tft.setTextColor(TFT_WHITE, headerCol);
  tft.setTextDatum(ML_DATUM);
  tft.drawString("TOSHIBA CNC", 110, 22, 4);

  // --- Main Status Card ---
  uint16_t cardBorder = g_usbMounted ? TFT_ORANGE : TFT_CYAN;
  tft.drawRoundRect(16, 56, 448, 162, 10, cardBorder);
  tft.fillRoundRect(18, 58, 444, 158, 8, 0x10A2);

  tft.setTextDatum(TL_DATUM);
  if (!g_sdReady) {
    tft.setTextColor(TFT_RED, 0x10A2);
    tft.drawString("ERROR: NO MICROSD CARD!", 32, 76, 4);
    tft.setTextColor(TFT_LIGHTGREY, 0x10A2);
    tft.drawString("Insert a FAT32 formatted MicroSD card", 32, 118, 2);
    tft.drawString("and press the Reset button on the board.", 32, 142, 2);
  } else if (g_usbMounted) {
    tft.setTextColor(TFT_ORANGE, 0x10A2);
    tft.drawString("STATUS: USB MOUNTED TO CNC", 32, 72, 4);
    tft.setTextColor(TFT_WHITE, 0x10A2);
    tft.drawString("SD card is visible as USB on TOSHIBA CNC.", 32, 112, 2);
    tft.drawString("Read your program on the CNC, then tap", 32, 136, 2);
    tft.drawString("EJECT USB below (or upload to auto-eject).", 32, 160, 2);
    tft.setTextColor(g_wifiConnected ? TFT_YELLOW : TFT_RED, 0x10A2);
    String usbWifiLine = g_wifiConnected
      ? ("Web: http://" + g_ipAddressStr)
      : "WiFi Disconnected! Auto-reconnecting...";
    tft.drawString(usbWifiLine, 32, 188, 2);
  } else if (!g_wifiConnected) {
    tft.setTextColor(TFT_RED, 0x10A2);
    tft.drawString("STATUS: WIFI DISCONNECTED!", 32, 72, 4);

    tft.setTextColor(TFT_YELLOW, 0x10A2);
    tft.drawString("Reconnecting to: " + String(WIFI_SSID), 32, 112, 2);
    tft.setTextColor(TFT_LIGHTGREY, 0x10A2);
    tft.drawString("Auto-retry every " + String(WIFI_RETRY_INTERVAL_MS / 1000) + "s. USB Mount still works.", 32, 138, 2);

    String statLine = "SD Card: " + String(g_sdTotalMB) + " MB  |  Files: " + String(g_fileCount);
    tft.drawString(statLine, 32, 166, 2);

    String lastLine = "Last file: " + g_lastFileName;
    if (lastLine.length() > 46) lastLine = lastLine.substring(0, 43) + "...";
    tft.setTextColor(TFT_CYAN, 0x10A2);
    tft.drawString(lastLine, 32, 190, 2);
  } else {
    tft.setTextColor(TFT_GREEN, 0x10A2);
    tft.drawString("STATUS: WIFI MODE (READY)", 32, 72, 4);

    tft.setTextColor(TFT_CYAN, 0x10A2);
    tft.drawString("Web: http://" + g_ipAddressStr, 32, 108, 4);

    tft.setTextColor(TFT_LIGHTGREY, 0x10A2);
    tft.drawString("Or: http://" + String(MDNS_HOSTNAME) + ".local", 32, 144, 2);

    String statLine = "SD Card: " + String(g_sdTotalMB) + " MB  |  Files: " + String(g_fileCount);
    tft.drawString(statLine, 32, 168, 2);

    String lastLine = "Last file: " + g_lastFileName;
    if (lastLine.length() > 46) lastLine = lastLine.substring(0, 43) + "...";
    tft.setTextColor(TFT_YELLOW, 0x10A2);
    tft.drawString(lastLine, 32, 190, 2);
  }

  // --- Bottom Action Touch Button ---
  uint16_t btnColor = !g_sdReady ? TFT_DARKGREY : (g_usbMounted ? TFT_RED : 0x0540);
  tft.fillRoundRect(BTN_X, BTN_Y, BTN_W, BTN_H, 12, btnColor);
  tft.drawRoundRect(BTN_X, BTN_Y, BTN_W, BTN_H, 12, TFT_WHITE);

  tft.setTextColor(TFT_WHITE, btnColor);
  tft.setTextDatum(MC_DATUM);
  if (!g_sdReady) {
    tft.drawString("INSERT MICROSD CARD", BTN_X + BTN_W / 2, BTN_Y + BTN_H / 2, 4);
  } else if (g_usbMounted) {
    tft.drawString("EJECT USB (DISCONNECT)", BTN_X + BTN_W / 2, BTN_Y + BTN_H / 2, 4);
  } else {
    tft.drawString("MOUNT TO CNC (USB ON)", BTN_X + BTN_W / 2, BTN_Y + BTN_H / 2, 4);
  }
#endif
}

void handleTouch() {
#if ENABLE_DISPLAY && ENABLE_TOUCH
  static uint32_t lastTapMs = 0;
  if (millis() - lastTapMs < 600) return; // 600ms debounce

  if (ft6336u.read_td_status() > 0) {
    int rawX = ft6336u.read_touch1_x();
    int rawY = ft6336u.read_touch1_y();

    // Map portrait raw touch (320x480) to landscape screen (480x320)
    int tx = 0, ty = 0;
    if (SCREEN_ROTATION == 1) {
      tx = rawY;
      ty = SCREEN_HEIGHT - rawX;
    } else if (SCREEN_ROTATION == 3) {
      tx = SCREEN_WIDTH - rawY;
      ty = rawX;
    } else {
      tx = rawX;
      ty = rawY;
    }

    if (g_tftMode == TFT_MODE_UPLOADING) {
      return; // Ignore taps while writing file to SD
    }

    if (g_tftMode == TFT_MODE_UPLOAD_DONE) {
      // Check HOME button
      if (tx >= BTN_X && tx <= (BTN_X + BTN_W) && ty >= BTN_Y && ty <= (BTN_Y + BTN_H)) {
        lastTapMs = millis();
        g_tftMode = TFT_MODE_MAIN;
        drawScreen();
      }
      return;
    }

    if (g_tftMode == TFT_MODE_CONFIRM) {
      // Check CANCEL button
      if (tx >= CANCEL_X && tx <= (CANCEL_X + CANCEL_W) && ty >= CANCEL_Y && ty <= (CANCEL_Y + CANCEL_H)) {
        lastTapMs = millis();
        g_tftMode = TFT_MODE_MAIN;
        drawScreen();
        return;
      }
      // Check CONFIRM button
      if (tx >= OK_X && tx <= (OK_X + OK_W) && ty >= OK_Y && ty <= (OK_Y + OK_H)) {
        lastTapMs = millis();
        bool doMount = g_tftConfirmMount;
        g_tftMode = TFT_MODE_MAIN;
        if (g_sdReady && !g_isUploading) {
          if (doMount) mountUsbToCnc();
          else unmountUsbFromCnc();
        } else {
          drawScreen();
        }
        return;
      }
    } else if (tx >= BTN_X && tx <= (BTN_X + BTN_W) && ty >= BTN_Y && ty <= (BTN_Y + BTN_H)) {
      lastTapMs = millis();
      if (g_sdReady && !g_isUploading) {
        // Open confirmation screen instead of switching immediately
        g_tftMode = TFT_MODE_CONFIRM;
        g_tftConfirmMount = !g_usbMounted;
        g_tftConfirmOpenMs = millis();
        drawScreen();
      }
    }
  }
#endif
}

// ============================================================================
// 6. LOCAL WIFI CONNECTION & AUTO-RECONNECT MONITOR (NO AP MODE)
// ============================================================================
void setupWiFi() {
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);         // Disable WiFi modem sleep for maximum upload speed!
  WiFi.setAutoReconnect(false); // We manage clean periodic retries ourselves
  WiFi.setHostname(MDNS_HOSTNAME);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

#if ENABLE_DISPLAY
  tft.fillScreen(TFT_BLACK);
  tft.setTextDatum(MC_DATUM);

  // AESI logo badge & machine name on boot screen
  tft.fillRoundRect(SCREEN_WIDTH / 2 - 58, 32, 116, 40, 8, 0x05BF);
  tft.drawRoundRect(SCREEN_WIDTH / 2 - 58, 32, 116, 40, 8, TFT_WHITE);
  tft.setTextColor(TFT_WHITE, 0x05BF);
  tft.drawString("AESI", SCREEN_WIDTH / 2, 52, 4);

  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.drawString("TOSHIBA CNC", SCREEN_WIDTH / 2, 98, 4);

  tft.setTextColor(TFT_CYAN, TFT_BLACK);
  tft.drawString("Connecting to WiFi...", SCREEN_WIDTH / 2, 148, 4);
  tft.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
  tft.drawString(WIFI_SSID, SCREEN_WIDTH / 2, 180, 2);

  // Boot progress bar frame (0% -> 100% over 10 seconds)
  const int barX = 60, barY = 208, barW = 360, barH = 20;
  tft.drawRoundRect(barX - 2, barY - 2, barW + 4, barH + 4, 6, TFT_LIGHTGREY);
  tft.fillRect(barX, barY, barW, barH, 0x0841);

  tft.setTextColor(TFT_DARKGREY, TFT_BLACK);
  tft.drawString("Developed by Phuc Tran (Felix)", SCREEN_WIDTH / 2, 294, 2);

  const uint32_t BOOT_SPLASH_MS = 10000; // 10-second startup progress bar
  uint32_t startMs = millis();
  int lastFillW = 0;
  int lastPct = -1;
  bool wifiShownConnected = false;

  while (true) {
    uint32_t elapsed = millis() - startMs;
    bool connected = (WiFi.status() == WL_CONNECTED);

    if (connected && !wifiShownConnected) {
      wifiShownConnected = true;
      tft.fillRect(20, 130, 440, 62, TFT_BLACK);
      tft.setTextColor(TFT_GREEN, TFT_BLACK);
      tft.drawString("WiFi Connected!", SCREEN_WIDTH / 2, 148, 4);
      tft.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
      tft.drawString(WiFi.localIP().toString(), SCREEN_WIDTH / 2, 180, 2);
    }

    int pct = (int)((100UL * elapsed) / BOOT_SPLASH_MS);
    if (pct > 100) pct = 100;

    int fillW = (barW * pct) / 100;
    if (fillW > lastFillW) {
      tft.fillRect(barX + lastFillW, barY, fillW - lastFillW, barH, TFT_CYAN);
      lastFillW = fillW;
    }
    if (pct != lastPct) {
      lastPct = pct;
      tft.fillRect(SCREEN_WIDTH / 2 - 48, 238, 96, 28, TFT_BLACK);
      tft.setTextColor(TFT_WHITE, TFT_BLACK);
      tft.drawString(String(pct) + "%", SCREEN_WIDTH / 2, 252, 4);
    }

    if (elapsed >= BOOT_SPLASH_MS) {
      break;
    }
    delay(40);
  }
#else
  uint32_t startMs = millis();
  while (WiFi.status() != WL_CONNECTED && (millis() - startMs) < 10000) {
    delay(250);
  }
#endif

  if (WiFi.status() == WL_CONNECTED) {
    g_wifiConnected = true;
    g_ipAddressStr = WiFi.localIP().toString();
    MDNS.begin(MDNS_HOSTNAME);
  } else {
    g_wifiConnected = false;
    g_ipAddressStr = "Disconnected";
    g_lastWifiRetryMs = millis();
  }
}

void handleWiFiMonitor() {
  bool nowConnected = (WiFi.status() == WL_CONNECTED);

  if (nowConnected && !g_wifiConnected) {
    // WiFi just reconnected!
    g_wifiConnected = true;
    g_ipAddressStr = WiFi.localIP().toString();
    MDNS.end();
    MDNS.begin(MDNS_HOSTNAME);
    if (g_tftMode == TFT_MODE_MAIN) {
      drawScreen();
    }
  } else if (!nowConnected && g_wifiConnected) {
    // WiFi connection was just lost!
    g_wifiConnected = false;
    g_ipAddressStr = "Disconnected";
    g_lastWifiRetryMs = millis();
    if (g_tftMode == TFT_MODE_MAIN) {
      drawScreen();
    }
  } else if (!nowConnected) {
    // Periodically retry connecting in the background
    uint32_t now = millis();
    if ((now - g_lastWifiRetryMs) >= WIFI_RETRY_INTERVAL_MS) {
      g_lastWifiRetryMs = now;
      WiFi.disconnect(false, false);
      WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    }
  }
}

// ============================================================================
// 7. MAIN SETUP & LOOP
// ============================================================================
void setup() {
  // 1. Initialize TFT display and capacitive touch
#if ENABLE_DISPLAY
  pinMode(TFT_BL_PIN, OUTPUT);
  digitalWrite(TFT_BL_PIN, HIGH);
  tft.init();
  tft.setRotation(SCREEN_ROTATION);
  tft.fillScreen(TFT_BLACK);
#endif

#if ENABLE_TOUCH
  ft6336u.begin();
#endif

  // 2. Initialize MicroSD card (SD_MMC)
  g_sdReady = initSdCard();
  if (g_sdReady) {
    refreshSdStats();

    // 3. Configure USB Mass Storage (kept DISCONNECTED from CNC at boot)
    msc.vendorID(USB_VENDOR_ID);
    msc.productID(USB_PRODUCT_ID);
    msc.productRevision(USB_PRODUCT_REV);
    msc.onRead(onUsbRead);
    msc.onWrite(onUsbWrite);
    msc.onStartStop(onUsbStartStop);
    msc.isWritable(USB_WRITABLE);
    msc.mediaPresent(false);
    msc.begin(SD_MMC.numSectors(), SD_MMC.sectorSize());
    USB.begin();

    // Disconnect USB data lines immediately so CNC sees no USB in WiFi mode
    delay(100);
    tud_disconnect();
  }

  // 4. Connect WiFi & start Web Server
  setupWiFi();
  setupWebServer();

  // 5. Render main status UI
  drawScreen();
}

void loop() {
  handleWiFiMonitor();
  handleFastUploadServer();
  server.handleClient();
  handleTouch();

  // Auto-cancel touchscreen confirmation dialog after 15 seconds of inactivity
  if (g_tftMode == TFT_MODE_CONFIRM && (millis() - g_tftConfirmOpenMs > TFT_CONFIRM_TIMEOUT_MS)) {
    g_tftMode = TFT_MODE_MAIN;
    drawScreen();
  }

  // Handle safe eject request sent by CNC host
  if (g_hostRequestedEject) {
    unmountUsbFromCnc();
  }

  // Skip delay while actively uploading for maximum throughput
  if (!g_isUploading) {
    delay(2);
  }
}
