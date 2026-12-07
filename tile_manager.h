#pragma once

#include <stdint.h>
#include "gfx_compat.h"
#include <FS.h>
#ifndef TARGET_M5_POEP4
#include <SD.h>
#endif
#include <LittleFS.h>
#include "micropolis_defs.h"
#include "cyd_tiles.h"

// =============================================================================
// Micropolis TileSheet Manager for CYD ESP32-8048S043
// Loads official Micropolis `tiles.png` into 8MB Octal PSRAM via LovyanGFX
// Provides zero-copy high-speed tile rendering with procedural fallback
// =============================================================================

class TileManager {
public:
    TileManager()
        : tileSheet(nullptr), sheetBuf(nullptr), sheetCols(0), sheetRows(0), isLoaded(false) {}

    ~TileManager() {
        unload();
    }

    void unload() {
        if (tileSheet) {
            tileSheet->deleteSprite();
            delete tileSheet;
            tileSheet = nullptr;
        }
        sheetBuf = nullptr;
        isLoaded = false;
    }

    // -------------------------------------------------------------------------
    // Inspect PNG width and height from file header (big-endian at offset 16)
    // -------------------------------------------------------------------------
    static bool getPngDimensions(fs::FS& fs, const char* path, uint32_t& outW, uint32_t& outH) {
        File f = fs.open(path, "r");
        if (!f) return false;

        uint8_t header[24];
        size_t n = f.read(header, sizeof(header));
        f.close();

        if (n < 24) return false;
        // Verify PNG magic: 0x89 'P' 'N' 'G' '\r' '\n' 0x1A '\n'
        if (header[0] != 0x89 || header[1] != 0x50 || header[2] != 0x4E || header[3] != 0x47) {
            return false;
        }

        // IHDR chunk width and height (bytes 16..23)
        outW = (header[16] << 24) | (header[17] << 16) | (header[18] << 8) | header[19];
        outH = (header[20] << 24) | (header[21] << 16) | (header[22] << 8) | header[23];
        return (outW > 0 && outH > 0);
    }

    // -------------------------------------------------------------------------
    // Load tiles.png into PSRAM
    // -------------------------------------------------------------------------
    bool load(LovyanGFX& gfx, fs::FS& fs, const char* path) {
        unload();

        uint32_t pngW = 0, pngH = 0;
        if (!getPngDimensions(fs, path, pngW, pngH)) {
            Serial.printf("[TileManager] Could not read PNG header: %s\n", path);
            return false;
        }

        Serial.printf("[TileManager] Found %s (%u x %u px)\n", path, (unsigned)pngW, (unsigned)pngH);

        // Create 16-bit RGB565 Sprite in PSRAM
        tileSheet = new LGFX_Sprite(&gfx);
        tileSheet->setPsram(true);
        tileSheet->setColorDepth(16);

        if (!tileSheet->createSprite(pngW, pngH)) {
            Serial.println("[TileManager] Failed to allocate sprite in PSRAM!");
            delete tileSheet;
            tileSheet = nullptr;
            return false;
        }

        // Decode PNG into PSRAM Sprite
        Serial.println("[TileManager] Decoding PNG into PSRAM...");
        tileSheet->drawPngFile(fs, path, 0, 0);

        sheetWidth = pngW;
        sheetHeight = pngH;
        sheetCols = pngW / 16;
        sheetRows = pngH / 16;
        sheetBuf = (uint16_t*)tileSheet->getBuffer();
        isLoaded = (sheetBuf != nullptr && sheetCols > 0);

        Serial.printf("[TileManager] Successfully loaded tileset (%d cols x %d rows = %d tiles)\n",
                      sheetCols, sheetRows, sheetCols * sheetRows);
        return isLoaded;
    }

    // Attempt loading from provided MicroSD FS first, then LittleFS
    bool init(LovyanGFX& gfx, fs::FS* sdFs) {
        if (sdFs && sdFs->exists("/tiles.png")) {
            if (load(gfx, *sdFs, "/tiles.png")) return true;
        }
        if (LittleFS.exists("/tiles.png")) {
            if (load(gfx, LittleFS, "/tiles.png")) return true;
        }
        Serial.println("[TileManager] tiles.png not found. Using procedural tile renderer fallback.");
        return false;
    }

#ifndef TARGET_M5_POEP4
    // Backward-compatible overload for ESP32-S3 SPI SD
    bool init(LovyanGFX& gfx, bool hasSD) {
        return init(gfx, hasSD ? (fs::FS*)&SD : nullptr);
    }
#endif

    bool hasTileSheet() const { return isLoaded; }

    // -------------------------------------------------------------------------
    // Render Single 16x16 Tile (with canonical Micropolis LIGHTNINGBOLT blink)
    // -------------------------------------------------------------------------
    inline void drawTile(LovyanGFX& gfx, int dstX, int dstY, uint16_t tileRaw, bool blinkUnpowered = false) {
        bool showLightning = blinkUnpowered && (tileRaw & ZONEBIT) && !(tileRaw & PWRBIT);
        if (!isLoaded || !sheetBuf) {
            // Procedural fallback
            drawTile16(gfx, dstX, dstY, showLightning ? (uint16_t)LIGHTNINGBOLT : tileRaw);
            return;
        }

        uint16_t tid = showLightning ? (uint16_t)LIGHTNINGBOLT : (uint16_t)(tileRaw & TILE_MASK);

        int col = tid % sheetCols;
        int row = tid / sheetCols;

        if (row >= sheetRows) {
            // Out of bounds fallback
            drawTile16(gfx, dstX, dstY, showLightning ? (uint16_t)LIGHTNINGBOLT : tileRaw);
            return;
        }

        int srcX = col * 16;
        int srcY = row * 16;

        // Copy 16 rows from PSRAM buffer to tileBuffer and push via display bus
        static uint16_t tilePixelBuf[16 * 16];
        for (int r = 0; r < 16; r++) {
            const uint16_t* srcRow = sheetBuf + (srcY + r) * sheetWidth + srcX;
            memcpy(&tilePixelBuf[r * 16], srcRow, 16 * sizeof(uint16_t));
        }

        gfx.pushImage(dstX, dstY, 16, 16, tilePixelBuf);
    }

    // -------------------------------------------------------------------------
    // Direct PSRAM-to-PSRAM 16x16 Tile Copy into a 16-bit Offscreen LGFX_Sprite
    // Ideal for high-resolution 1920x1080 (7,040 tiles/frame) on ESP32-P4
    // -------------------------------------------------------------------------
    inline void drawTileFast(LGFX_Sprite& dst, int dstX, int dstY, uint16_t tileRaw, bool blinkUnpowered = false) {
        bool showLightning = blinkUnpowered && (tileRaw & ZONEBIT) && !(tileRaw & PWRBIT);
        uint16_t* dstBuf = (uint16_t*)dst.getBuffer();
        if (!isLoaded || !sheetBuf || !dstBuf) {
            drawTile16(dst, dstX, dstY, showLightning ? (uint16_t)LIGHTNINGBOLT : tileRaw);
            return;
        }

        uint16_t tid = showLightning ? (uint16_t)LIGHTNINGBOLT : (uint16_t)(tileRaw & TILE_MASK);
        int col = tid % sheetCols;
        int row = tid / sheetCols;
        int dstW = dst.width();
        int dstH = dst.height();
        if (row >= sheetRows || dstX < 0 || dstY < 0 || dstX + 16 > dstW || dstY + 16 > dstH) {
            drawTile16(dst, dstX, dstY, showLightning ? (uint16_t)LIGHTNINGBOLT : tileRaw);
            return;
        }

        int srcX = col * 16;
        int srcY = row * 16;
        for (int r = 0; r < 16; r++) {
            const uint16_t* srcRow = sheetBuf + (srcY + r) * sheetWidth + srcX;
            uint16_t*       dstRow = dstBuf + (dstY + r) * dstW + dstX;
            memcpy(dstRow, srcRow, 16 * sizeof(uint16_t));
        }
    }

private:
    LGFX_Sprite* tileSheet;
    uint16_t*    sheetBuf;
    int          sheetWidth;
    int          sheetHeight;
    int          sheetCols;
    int          sheetRows;
    bool         isLoaded;
};
