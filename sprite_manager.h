#pragma once

#include <stdint.h>
#include <stdio.h>
#include "gfx_compat.h"
#include <FS.h>
#include <SD.h>

#include <LittleFS.h>
#include "micropolis_defs.h"
#include "cyd_sprites.h"
#include "tile_manager.h"

// =============================================================================
// Micropolis Sprite PNG Manager for CYD ESP32-8048S043
// Decodes sprite PNG assets into ESP32-S3 Octal PSRAM with alpha transparency
// (chroma-keyed onto 16-bit RGB565 sprites) and per-frame procedural fallback.
//
// Supported PNG Layouts (checked in order: MicroSD -> LittleFS):
//   1. Packed sprite sheet: /sprites.png
//      - 16 columns x 8 rows of 48x48 px cells (768 x 384 px)
//      - Row = (SpriteType - 1) [0..7], Col = (frame - 1) [0..15]
//   2. Individual frame PNGs: /sprites/obj<type>-<frame-1>.png
//      - Matches canonical Micropolis obj1-0..obj8-4 naming
// =============================================================================

class SpriteManager {
public:
    static constexpr int      SPRITE_MAX_FRAMES  = 16;
    static constexpr int      SPRITE_SHEET_CELL  = 48;
    static constexpr uint16_t SPRITE_TRANS_KEY   = 0xF81F; // Magenta chroma key

    SpriteManager() : loadedFrameCount(0) {
        memset(frameSprites, 0, sizeof(frameSprites));
    }

    ~SpriteManager() {
        unload();
    }

    void unload() {
        for (int t = 0; t < SPRITE_COUNT; t++) {
            for (int f = 0; f < SPRITE_MAX_FRAMES; f++) {
                if (frameSprites[t][f]) {
                    frameSprites[t][f]->deleteSprite();
                    delete frameSprites[t][f];
                    frameSprites[t][f] = nullptr;
                }
            }
        }
        loadedFrameCount = 0;
    }

    static uint8_t getExpectedFrameCount(SpriteType type) {
        switch (type) {
            case SPRITE_TRAIN:      return 5;
            case SPRITE_HELICOPTER: return 8;
            case SPRITE_AIRPLANE:   return 11;
            case SPRITE_SHIP:       return 8;
            case SPRITE_MONSTER:    return 16;
            case SPRITE_TORNADO:    return 3;
            case SPRITE_EXPLOSION:  return 6;
            case SPRITE_BUS:        return 5;
            default:                return 0;
        }
    }

    static void getExpectedSize(SpriteType type, int& w, int& h) {
        switch (type) {
            case SPRITE_TRAIN:
            case SPRITE_HELICOPTER:
            case SPRITE_BUS:
                w = 32; h = 32;
                break;
            case SPRITE_AIRPLANE:
            case SPRITE_SHIP:
            case SPRITE_MONSTER:
            case SPRITE_TORNADO:
            case SPRITE_EXPLOSION:
                w = 48; h = 48;
                break;
            default:
                w = 32; h = 32;
                break;
        }
    }

    // -------------------------------------------------------------------------
    // Load a Single Frame PNG into PSRAM Sprite
    // -------------------------------------------------------------------------
    bool loadFramePng(LovyanGFX& gfx, fs::FS& fs, const char* path,
                      SpriteType type, uint8_t frameIdx) {
        if (type <= SPRITE_NOTUSED || type >= SPRITE_COUNT) return false;
        if (frameIdx >= SPRITE_MAX_FRAMES) return false;

        uint32_t pngW = 0, pngH = 0;
        if (!TileManager::getPngDimensions(fs, path, pngW, pngH)) {
            return false;
        }
        if (pngW == 0 || pngH == 0 || pngW > 64 || pngH > 64) {
            Serial.printf("[SpriteManager] Unsupported sprite PNG dimensions (%ux%u): %s\n",
                          (unsigned)pngW, (unsigned)pngH, path);
            return false;
        }

        if (frameSprites[type][frameIdx]) {
            frameSprites[type][frameIdx]->deleteSprite();
            delete frameSprites[type][frameIdx];
            frameSprites[type][frameIdx] = nullptr;
            if (loadedFrameCount > 0) loadedFrameCount--;
        }

        LGFX_Sprite* sp = new LGFX_Sprite(&gfx);
        sp->setPsram(true);
        sp->setColorDepth(16);
        if (!sp->createSprite((int)pngW, (int)pngH)) {
            delete sp;
            return false;
        }

        // Pre-fill with transparency key so alpha==0 PNG pixels stay transparent
        sp->fillSprite(SPRITE_TRANS_KEY);
        if (!sp->drawPngFile(fs, path, 0, 0)) {
            sp->deleteSprite();
            delete sp;
            return false;
        }

        frameSprites[type][frameIdx] = sp;
        loadedFrameCount++;
        return true;
    }

    // -------------------------------------------------------------------------
    // Load Packed Sprite Sheet (/sprites.png: 16 cols x 8 rows of 48x48 cells)
    // -------------------------------------------------------------------------
    bool loadSpriteSheet(LovyanGFX& gfx, fs::FS& fs, const char* path) {
        uint32_t pngW = 0, pngH = 0;
        if (!TileManager::getPngDimensions(fs, path, pngW, pngH)) {
            return false;
        }

        int cols = (int)(pngW / SPRITE_SHEET_CELL);
        int rows = (int)(pngH / SPRITE_SHEET_CELL);
        if (cols <= 0 || rows <= 0) {
            Serial.printf("[SpriteManager] Invalid sprite sheet size: %ux%u\n",
                          (unsigned)pngW, (unsigned)pngH);
            return false;
        }

        Serial.printf("[SpriteManager] Loading sheet %s (%ux%u px, %dx%d cells)...\n",
                      path, (unsigned)pngW, (unsigned)pngH, cols, rows);

        LGFX_Sprite* sheet = new LGFX_Sprite(&gfx);
        sheet->setPsram(true);
        sheet->setColorDepth(16);
        if (!sheet->createSprite((int)pngW, (int)pngH)) {
            Serial.println("[SpriteManager] Failed to allocate sprite sheet in PSRAM!");
            delete sheet;
            return false;
        }

        sheet->fillSprite(SPRITE_TRANS_KEY);
        if (!sheet->drawPngFile(fs, path, 0, 0)) {
            Serial.printf("[SpriteManager] Failed to decode PNG: %s\n", path);
            sheet->deleteSprite();
            delete sheet;
            return false;
        }

        unload();

        for (int t = SPRITE_TRAIN; t < SPRITE_COUNT; t++) {
            int row = t - 1;
            if (row >= rows) break;

            SpriteType stype = (SpriteType)t;
            uint8_t maxF = getExpectedFrameCount(stype);
            int expectedW = 0, expectedH = 0;
            getExpectedSize(stype, expectedW, expectedH);

            for (uint8_t f = 0; f < maxF && f < cols; f++) {
                LGFX_Sprite* cell = new LGFX_Sprite(&gfx);
                cell->setPsram(true);
                cell->setColorDepth(16);
                if (!cell->createSprite(expectedW, expectedH)) {
                    delete cell;
                    continue;
                }

                cell->fillSprite(SPRITE_TRANS_KEY);
                const uint16_t* buf = (const uint16_t*)cell->getBuffer();
                uint16_t nativeKey = buf ? buf[0] : SPRITE_TRANS_KEY;

                // Slice cell (col * 48, row * 48) into per-frame PSRAM sprite
                int srcX = (int)f * SPRITE_SHEET_CELL;
                int srcY = row * SPRITE_SHEET_CELL;
                sheet->pushSprite(cell, -srcX, -srcY);

                // Keep only cells containing at least one opaque pixel
                bool hasArtwork = false;
                if (buf) {
                    int totalPx = expectedW * expectedH;
                    for (int p = 0; p < totalPx; p++) {
                        if (buf[p] != nativeKey) {
                            hasArtwork = true;
                            break;
                        }
                    }
                }

                if (hasArtwork) {
                    frameSprites[t][f] = cell;
                    loadedFrameCount++;
                } else {
                    cell->deleteSprite();
                    delete cell;
                }
            }
        }

        sheet->deleteSprite();
        delete sheet;

        Serial.printf("[SpriteManager] Loaded %d frames from %s\n", loadedFrameCount, path);
        return loadedFrameCount > 0;
    }

    // -------------------------------------------------------------------------
    // Load Individual Sprite PNGs (/sprites/obj<type>-<frame-1>.png)
    // -------------------------------------------------------------------------
    int loadIndividualSprites(LovyanGFX& gfx, fs::FS& fs, const char* dirPath = "/sprites") {
        int loaded = 0;
        char pathBuf[64];

        for (int t = SPRITE_TRAIN; t < SPRITE_COUNT; t++) {
            SpriteType stype = (SpriteType)t;
            uint8_t maxF = getExpectedFrameCount(stype);
            for (uint8_t f = 0; f < maxF; f++) {
                snprintf(pathBuf, sizeof(pathBuf), "%s/obj%d-%u.png", dirPath, t, (unsigned)f);
                if (fs.exists(pathBuf)) {
                    if (loadFramePng(gfx, fs, pathBuf, stype, f)) {
                        loaded++;
                    }
                }
            }
        }
        return loaded;
    }

    // -------------------------------------------------------------------------
    // Auto-Initialize: MicroSD -> LittleFS (Sheet first, then individual PNGs)
    // -------------------------------------------------------------------------
    bool init(LovyanGFX& gfx, fs::FS* sdFs) {
        unload();

        if (sdFs) {
            if (sdFs->exists("/sprites.png") && loadSpriteSheet(gfx, *sdFs, "/sprites.png")) {
                return true;
            }
            if (loadIndividualSprites(gfx, *sdFs, "/sprites") > 0) {
                Serial.printf("[SpriteManager] Loaded %d individual PNG frames from SD:/sprites\n", loadedFrameCount);
                return true;
            }
        }

        if (LittleFS.exists("/sprites.png") && loadSpriteSheet(gfx, LittleFS, "/sprites.png")) {
            return true;
        }
        if (loadIndividualSprites(gfx, LittleFS, "/sprites") > 0) {
            Serial.printf("[SpriteManager] Loaded %d individual PNG frames from LittleFS:/sprites\n", loadedFrameCount);
            return true;
        }

        Serial.println("[SpriteManager] Sprite PNGs not found. Using procedural sprite renderer.");
        return false;
    }

#ifndef TARGET_M5_POEP4
    // Backward-compatible overload for ESP32-S3 SPI SD
    bool init(LovyanGFX& gfx, bool hasSD) {
        return init(gfx, hasSD ? (fs::FS*)&SD : nullptr);
    }
#endif

    bool hasSpritePngs() const { return loadedFrameCount > 0; }
    int  getLoadedFrameCount() const { return loadedFrameCount; }

    // -------------------------------------------------------------------------
    // Render Single Sprite (PNG if loaded for this type/frame, else procedural)
    // -------------------------------------------------------------------------
    inline void drawSprite(LovyanGFX& gfx, int cx, int cy, const SimSprite& s) {
        if (s.frame == 0 || s.type <= SPRITE_NOTUSED || s.type >= SPRITE_COUNT) return;

        uint8_t frameIdx = (uint8_t)(s.frame - 1);
        if (frameIdx < SPRITE_MAX_FRAMES) {
            LGFX_Sprite* sp = frameSprites[s.type][frameIdx];
            if (sp) {
                int dstX = cx - (sp->width() / 2);
                int dstY = cy - (sp->height() / 2);
                sp->pushSprite(&gfx, dstX, dstY, SPRITE_TRANS_KEY);
                return;
            }
        }

        drawProceduralSprite(gfx, cx, cy, s);
    }

    // -------------------------------------------------------------------------
    // Render All Active Sprites Clipped to Viewport
    // -------------------------------------------------------------------------
    inline void drawAllSprites(LovyanGFX& gfx,
                               const SimSprite* sprites,
                               int maxSprites,
                               int16_t camX, int16_t camY,
                               int viewX, int viewY, int viewW, int viewH) {
        gfx.setClipRect(viewX, viewY, viewW, viewH);

        int camPxX = (int)camX * 16;
        int camPxY = (int)camY * 16;

        for (int i = 0; i < maxSprites; i++) {
            const SimSprite& s = sprites[i];
            if (s.frame == 0) continue;

            int cx = viewX + (int)s.x - camPxX;
            int cy = viewY + (int)s.y - camPxY;

            int halfW = (s.width > 0 ? s.width : 48) / 2 + 4;
            int halfH = (s.height > 0 ? s.height : 48) / 2 + 4;
            if (cx + halfW < viewX || cx - halfW >= viewX + viewW ||
                cy + halfH < viewY || cy - halfH >= viewY + viewH) {
                continue;
            }

            drawSprite(gfx, cx, cy, s);
        }

        gfx.clearClipRect();
    }

private:
    LGFX_Sprite* frameSprites[SPRITE_COUNT][SPRITE_MAX_FRAMES];
    int          loadedFrameCount;
};
