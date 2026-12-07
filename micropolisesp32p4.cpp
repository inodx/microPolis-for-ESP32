#include <Arduino.h>
#include <LittleFS.h>
#include <SD_MMC.h>
#include <stdlib.h>
#include <string.h>
#include "gfx_compat.h"
#include "micropolis_engine.h"
#include "cyd_tiles.h"
#include "cyd_sprites.h"
#include "tile_manager.h"
#include "sprite_manager.h"
#include "p4_usb_mouse.h"

// =============================================================================
// Micropolis ESP32-P4 Edition (M5Stack Unit PoE-P4 + Add-on Display Out LT8912B)
// Display : 1920 x 1080 @ 30Hz HDMI via MIPI-DSI (M5GFX M5UnitPoEP4DisplayOut)
// Viewport: 1x Fixed Tile Scale (16x16 px/tile -> 110 x 64 tiles visible at once)
// Cursor  : Plan B Full-Screen 1920x1080 PSRAM Backbuffer + Atomic Union-Rect Blit
//           (Zero lcd.readRect, zero cursor-hide window, zero flicker!)
// Input   : USB Host HID Mouse (Display Out USB-A / PoE-P4 USB-C Host)
// Storage : SD_MMC 4-bit SDIO (with 1-bit & LittleFS fallback)
// =============================================================================

#ifndef P4_SD_CLK
#define P4_SD_CLK 11
#endif
#ifndef P4_SD_CMD
#define P4_SD_CMD 10
#endif
#ifndef P4_SD_D0
#define P4_SD_D0  12
#endif
#ifndef P4_SD_D1
#define P4_SD_D1  13
#endif
#ifndef P4_SD_D2
#define P4_SD_D2  8
#endif
#ifndef P4_SD_D3
#define P4_SD_D3  9
#endif

static AppDisplay::config_t makeP4DisplayConfig() {
    AppDisplay::config_t cfg;
    cfg.width        = 1920;
    cfg.height       = 1080;
    cfg.refresh_rate = 30;
    return cfg;
}

AppDisplay lcd(makeP4DisplayConfig());
MicropolisEngine engine;
TileManager tileMgr;
SpriteManager spriteMgr;
P4UsbMouse usbMouse(1920, 1080);

// Exact 1920 x 1080 1x Fixed-Scale Layout Geometry (zero wasted pixels)
static constexpr int SCREEN_W     = 1920;
static constexpr int SCREEN_H     = 1080;
static constexpr int HUD_H        = 56;
static constexpr int TOOLBAR_W    = 160;
static constexpr int VIEW_X       = TOOLBAR_W;                // 160
static constexpr int VIEW_Y       = HUD_H;                    // 56
static constexpr int VIEW_W       = SCREEN_W - TOOLBAR_W;     // 1760 (110 * 16 exact)
static constexpr int VIEW_H       = SCREEN_H - HUD_H;         // 1024 (64  * 16 exact)
static constexpr int TILE_SZ      = 16;                       // 1x fixed tile size
static constexpr int VIEW_TILES_X = VIEW_W / TILE_SZ;         // 110 tiles (out of 120)
static constexpr int VIEW_TILES_Y = VIEW_H / TILE_SZ;         // 64 tiles  (out of 100)

// Camera Viewport in Map Coordinates (0..10, 0..36)
int16_t camX = (WORLD_X - VIEW_TILES_X) / 2; // 5
int16_t camY = (WORLD_Y - VIEW_TILES_Y) / 2; // 18

// Plan B: Clean Full-Screen 1920x1080 Offscreen PSRAM Backbuffer (4.15 MB of 32 MB PSRAM)
// Always holds the cursor-free UI + map; cursor is baked in only during clipped push to lcd.
LGFX_Sprite screenSprite(&lcd);
bool screenSpriteReady = false;

static bool ensureScreenSprite() {
    if (screenSpriteReady) return true;
    screenSprite.setPsram(true);
    screenSprite.setColorDepth(16);
    if (!screenSprite.createSprite(SCREEN_W, SCREEN_H)) {
        Serial.println("[Display] ERROR: Failed to allocate 1920x1080 screenSprite in PSRAM!");
        return false;
    }
    screenSprite.fillScreen(TCOL_BLACK);
    screenSpriteReady = true;
    return true;
}

// Unified draw target (screenSprite in PSRAM; falls back to lcd only if PSRAM unavailable)
static inline LovyanGFX& canvas() {
    return screenSpriteReady ? (LovyanGFX&)screenSprite : (LovyanGFX&)lcd;
}

static inline void presentRect(int rx, int ry, int rw, int rh) {
    if (screenSpriteReady) {
        usbMouse.presentRect(screenSprite, lcd, rx, ry, rw, rh);
    }
}

// Mouse & Interaction Tracking
MouseState mouseState = {};
bool    isDraggingMap  = false;
bool    isRightPanning = false;
int16_t panPrevX       = -1;
int16_t panPrevY       = -1;
int16_t lastBuiltTileX = -1;
int16_t lastBuiltTileY = -1;
int16_t hoverTileX     = -1;
int16_t hoverTileY     = -1;
bool    prevMouseConn  = false;

// Minimap Window Geometry (3x map scale: 360 x 300 inside 366 x 336 window)
enum MinimapMode : uint8_t {
    MINIMAP_NORMAL    = 0,
    MINIMAP_TRAFFIC   = 1,
    MINIMAP_POWER     = 2,
    MINIMAP_POLLUTION = 3,
    MINIMAP_CRIME     = 4,
    MINIMAP_FIRE      = 5
};
static constexpr int MINIMAP_SCALE  = 3;
static constexpr int MINIMAP_HDR_H  = 30;
static constexpr int MINIMAP_MAP_OX = 3;
static constexpr int MINIMAP_MAP_OY = 33;
static constexpr int MINIMAP_W      = WORLD_X * MINIMAP_SCALE + 6;  // 366
static constexpr int MINIMAP_H      = WORLD_Y * MINIMAP_SCALE + 36; // 336
static constexpr int MINIMAP_X      = SCREEN_W - MINIMAP_W - 16;    // 1538
static constexpr int MINIMAP_Y      = SCREEN_H - MINIMAP_H - 16;    // 728

bool showMinimap = false;
MinimapMode minimapMode = MINIMAP_NORMAL;
bool unpoweredBlinkOn = false;

LGFX_Sprite minimapBaseSprite(&lcd);
LGFX_Sprite minimapSprite(&lcd);
bool minimapSpritesReady = false;
bool minimapBaseDirty = true;

// Speed Settings
enum GameSpeed { SPEED_PAUSE = 0, SPEED_NORMAL = 1, SPEED_FAST = 2 };
GameSpeed currentSpeed = SPEED_NORMAL;

// Storage State
bool hasSDCard = false;

static fs::FS& getActiveFS() {
    return hasSDCard ? (fs::FS&)SD_MMC : (fs::FS&)LittleFS;
}

// Advisor Toast (last message displayed briefly in HUD status area)
char     lastAdvisorMsg[48] = "";
uint32_t lastAdvisorMs      = 0;

// LOAD File-Selection Modal Dialog State (760 x 540 centered on 1920 x 1080)
static constexpr int MAX_LOAD_FILES     = 32;
static constexpr int LOAD_ROWS_PER_PAGE = 8;
struct LoadFileEntry {
    char     path[64];
    char     label[48];
    uint32_t size;
    bool     validSize;
};
bool showLoadDialog = false;
LoadFileEntry loadFiles[MAX_LOAD_FILES];
int loadFileCount   = 0;
int loadSelectedIdx = -1;
int loadPage        = 0;

static constexpr int LOAD_DLG_W    = 760;
static constexpr int LOAD_DLG_H    = 540;
static constexpr int LOAD_DLG_X    = (SCREEN_W - LOAD_DLG_W) / 2; // 580
static constexpr int LOAD_DLG_Y    = (SCREEN_H - LOAD_DLG_H) / 2; // 270
static constexpr int LOAD_HDR_H    = 44;
static constexpr int LOAD_LIST_Y   = LOAD_DLG_Y + LOAD_HDR_H + 10;
static constexpr int LOAD_ROW_H    = 50;
static constexpr int LOAD_FOOTER_Y = LOAD_DLG_Y + LOAD_DLG_H - 64;

// BUDGET Modal Dialog State & Geometry (760 x 560 centered on 1920 x 1080)
bool showBudgetDialog = false;
static constexpr int BDG_DLG_W  = 760;
static constexpr int BDG_DLG_H  = 560;
static constexpr int BDG_DLG_X  = (SCREEN_W - BDG_DLG_W) / 2; // 580
static constexpr int BDG_DLG_Y  = (SCREEN_H - BDG_DLG_H) / 2; // 260
static constexpr int BDG_HDR_H  = 44;
static constexpr int BDG_TAX_Y  = BDG_DLG_Y + 60;
static constexpr int BDG_ROW0_Y = BDG_DLG_Y + 124; // Roads
static constexpr int BDG_ROW1_Y = BDG_DLG_Y + 184; // Fire
static constexpr int BDG_ROW2_Y = BDG_DLG_Y + 244; // Police
static constexpr int BDG_SUM_Y  = BDG_DLG_Y + 314; // Summary box (h=156)
static constexpr int BDG_FTR_Y  = BDG_DLG_Y + BDG_DLG_H - 66;

// Tool Palette Configuration (16 tools x 64px = 1024px exact)
struct ToolButton {
    SimTool     tool;
    const char* label;
    const char* cost;
    uint16_t    iconColor;
};

const ToolButton TOOLS[] = {
    { TOOL_NONE,          "PAN / VIEW", "FREE",   0xFFFF },
    { TOOL_BULLDOZER,     "BULLDOZER",  "$1",     0xFD20 },
    { TOOL_ROAD,          "ROAD",       "$10",    TCOL_ROAD_LINE },
    { TOOL_POWERLINE,     "POWER LINE", "$5",     TCOL_WIRE_SPARK },
    { TOOL_RAIL,          "RAILWAY",    "$20",    TCOL_RAIL_STEEL },
    { TOOL_RESIDENTIAL,   "RESIDENT",   "$100",   0x5FE0 },
    { TOOL_COMMERCIAL,    "COMMERCE",   "$100",   0x4DDF },
    { TOOL_INDUSTRIAL,    "INDUSTRY",   "$100",   0xFCA0 },
    { TOOL_COAL_POWER,    "COAL PLANT", "$3000",  0xBDF7 },
    { TOOL_NUCLEAR_POWER, "NUCLEAR",    "$5000",  0xAD7F },
    { TOOL_FIRESTATION,   "FIRE DEPT",  "$500",   TCOL_FIRE_RED },
    { TOOL_POLICESTATION, "POLICE",     "$500",   TCOL_POLICE_BLUE },
    { TOOL_PARK,          "CITY PARK",  "$10",    0x3FE0 },
    { TOOL_STADIUM,       "STADIUM",    "$3000",  0x67E8 },
    { TOOL_SEAPORT,       "SEAPORT",    "$3000",  0x5EBF },
    { TOOL_AIRPORT,       "AIRPORT",    "$10000", 0xE71C }
};
static constexpr int NUM_TOOLS  = sizeof(TOOLS) / sizeof(TOOLS[0]);
static constexpr int TOOL_BTN_H = VIEW_H / NUM_TOOLS; // 64 px exact
int selectedToolIdx = 0;

// -----------------------------------------------------------------------------
// Forward Declarations
// -----------------------------------------------------------------------------
void renderHUD(bool present = true);
void renderToolbar(bool present = true);
void renderViewport(bool present = true);
void renderMinimap(bool forceRebuildBase = false, bool present = true);
void openLoadDialog();
void openBudgetDialog();

// -----------------------------------------------------------------------------
// Helper: .cty Scanner (Root & /cities)
// -----------------------------------------------------------------------------
static bool hasCtyExtension(const char* name) {
    if (!name) return false;
    size_t len = strlen(name);
    if (len < 4) return false;
    const char* ext = name + len - 4;
    return ext[0] == '.' &&
           (ext[1] == 'c' || ext[1] == 'C') &&
           (ext[2] == 't' || ext[2] == 'T') &&
           (ext[3] == 'y' || ext[3] == 'Y');
}

static int compareIgnoreCase(const char* a, const char* b) {
    while (*a && *b) {
        char ca = (*a >= 'A' && *a <= 'Z') ? (char)(*a + 32) : *a;
        char cb = (*b >= 'A' && *b <= 'Z') ? (char)(*b + 32) : *b;
        if (ca != cb) return (int)(unsigned char)ca - (int)(unsigned char)cb;
        a++;
        b++;
    }
    return (int)(unsigned char)*a - (int)(unsigned char)*b;
}

static void scanCityDir(fs::FS& fs, const char* dirPath) {
    fs::File dir = fs.open(dirPath);
    if (!dir || !dir.isDirectory()) {
        if (dir) dir.close();
        return;
    }

    fs::File entry = dir.openNextFile();
    while (entry && loadFileCount < MAX_LOAD_FILES) {
        if (!entry.isDirectory()) {
            const char* rawName = entry.name();
            if (rawName && rawName[0] != '\0') {
                const char* baseName = strrchr(rawName, '/');
                baseName = baseName ? (baseName + 1) : rawName;

                if (baseName[0] != '.' && hasCtyExtension(baseName)) {
                    char fullPath[64];
                    if (rawName[0] == '/') {
                        snprintf(fullPath, sizeof(fullPath), "%s", rawName);
                    } else if (strcmp(dirPath, "/") == 0) {
                        snprintf(fullPath, sizeof(fullPath), "/%s", rawName);
                    } else {
                        snprintf(fullPath, sizeof(fullPath), "%s/%s", dirPath, rawName);
                    }

                    bool dup = false;
                    for (int i = 0; i < loadFileCount; i++) {
                        if (strcmp(loadFiles[i].path, fullPath) == 0) {
                            dup = true;
                            break;
                        }
                    }

                    if (!dup) {
                        LoadFileEntry& dst = loadFiles[loadFileCount];
                        snprintf(dst.path, sizeof(dst.path), "%s", fullPath);
                        snprintf(dst.label, sizeof(dst.label), "%s", fullPath);
                        dst.size = (uint32_t)entry.size();
                        dst.validSize = (dst.size == CTY_FILE_SIZE) ||
                                        (dst.size == CTY_FILE_SIZE + CTY_MACBINARY_HEADER_SIZE);
                        loadFileCount++;
                    }
                }
            }
        }
        entry.close();
        entry = dir.openNextFile();
    }
    if (entry) entry.close();
    dir.close();
}

static void scanCityFiles() {
    loadFileCount   = 0;
    loadSelectedIdx = -1;
    loadPage        = 0;

    fs::FS& fs = getActiveFS();
    scanCityDir(fs, "/");
    scanCityDir(fs, "/cities");

    for (int i = 1; i < loadFileCount; i++) {
        LoadFileEntry key = loadFiles[i];
        int j = i - 1;
        while (j >= 0 && compareIgnoreCase(loadFiles[j].path, key.path) > 0) {
            loadFiles[j + 1] = loadFiles[j];
            j--;
        }
        loadFiles[j + 1] = key;
    }

    if (loadFileCount > 0) {
        loadSelectedIdx = 0;
        for (int i = 0; i < loadFileCount; i++) {
            if (loadFiles[i].validSize) {
                loadSelectedIdx = i;
                break;
            }
        }
    }
}

// -----------------------------------------------------------------------------
// UI Renderer: Top HUD Bar (1920 x 56, offscreen -> atomic cursor-baked blit)
// -----------------------------------------------------------------------------
static void drawHudButton(LovyanGFX& g, int x, int y, int w, int h, const char* text,
                          uint16_t bg, uint16_t fg, uint16_t border = TCOL_WHITE) {
    g.fillRect(x, y, w, h, bg);
    g.drawRect(x, y, w, h, border);
    g.setTextSize(2);
    g.setTextColor(fg, bg);
    int tx = x + (w - (int)strlen(text) * 12) / 2;
    int ty = y + (h - 16) / 2;
    g.setCursor(tx, ty);
    g.print(text);
}

void renderHUD(bool present) {
    LovyanGFX& g = canvas();
    const CityStats& s = engine.getStats();

    g.fillRect(0, 0, SCREEN_W, HUD_H - 1, 0x18E3);
    g.drawFastHLine(0, HUD_H - 1, SCREEN_W, 0x52AA);

    // 0. Title (matching S3 edition)
    g.setTextSize(2);
    g.setTextColor(0x5FE0, 0x18E3);
    g.setCursor(12, 18);
    g.print("MICROPOLIS ESP32");

    // 1. Date
    static const char* const kMonths[12] = {
        "JAN","FEB","MAR","APR","MAY","JUN","JUL","AUG","SEP","OCT","NOV","DEC"
    };
    g.setTextColor(TCOL_WHITE, 0x18E3);
    g.setCursor(216, 18);
    g.printf("%s %u", kMonths[s.month % 12], (unsigned)s.year);

    // 2. Funds
    g.setTextColor(0x5FE0, 0x18E3);
    g.setCursor(326, 18);
    g.printf("$%ld", (long)s.totalFunds);

    // 3. Population
    g.setTextColor(TCOL_WHITE, 0x18E3);
    g.setCursor(456, 18);
    g.printf("POP:%ld", (long)s.totalPop);

    // 4. TAX / Budget Button (x=602..710)
    char taxBuf[16];
    snprintf(taxBuf, sizeof(taxBuf), "TAX:%d%%", (int)s.cityTax);
    drawHudButton(g, 602, 8, 108, 40, taxBuf, 0x2965, TCOL_WHITE, 0x8410);

    // 5. RCI Demand Mini-Graph (x=720..816)
    g.fillRect(720, 4, 96, 48, 0x0841);
    g.drawRect(720, 4, 96, 48, 0x52AA);
    g.drawFastHLine(722, 26, 92, 0x8410);

    int rBar = constrain((int)(s.resValve / 110), -18, 18);
    int cBar = constrain((int)(s.comValve / 83),  -18, 18);
    int iBar = constrain((int)(s.indValve / 83),  -18, 18);

    auto drawRciBar = [&](int bx, int val, uint16_t col, char lbl) {
        if (val >= 0) {
            if (val > 0) g.fillRect(bx, 26 - val, 18, val, col);
        } else {
            g.fillRect(bx, 27, 18, -val, col);
        }
        g.setTextSize(1);
        g.setTextColor(col, 0x0841);
        g.setCursor(bx + 6, 42);
        g.print(lbl);
    };
    drawRciBar(730, rBar, 0x5FE0, 'R');
    drawRciBar(759, cBar, 0x4DDF, 'C');
    drawRciBar(788, iBar, 0xFFE0, 'I');

    // 6. Status / Power Alert / Score / Hover Coords / Advisor Toast (x=826..1086)
    g.fillRect(826, 6, 260, 44, 0x1082);
    g.drawRect(826, 6, 260, 44, 0x4208);
    if (s.powerShortage) {
        uint16_t pBg = unpoweredBlinkOn ? 0xD800 : 0x6000;
        g.fillRect(828, 8, 256, 40, pBg);
        g.setTextSize(2);
        g.setTextColor(0xFFE0, pBg);
        g.setCursor(866, 20);
        g.print("POWER SHORT!");
    } else if (lastAdvisorMsg[0] != '\0' && (millis() - lastAdvisorMs < 6000)) {
        g.setTextSize(1);
        g.setTextColor(0xFFE0, 0x1082);
        g.setCursor(834, 14);
        g.print("ADVISOR:");
        g.setTextColor(TCOL_WHITE, 0x1082);
        g.setCursor(834, 28);
        char clipped[42];
        snprintf(clipped, sizeof(clipped), "%.40s", lastAdvisorMsg);
        g.print(clipped);
    } else {
        g.setTextSize(1);
        g.setTextColor(0xAD55, 0x1082);
        g.setCursor(836, 12);
        g.printf("SCORE:%3d  POL:%3d  CRM:%3d",
                 (int)s.cityScore,
                 (int)engine.getPollutionAverage(),
                 (int)engine.getCrimeAverage());
        g.setTextColor(0x87E0, 0x1082);
        g.setCursor(836, 30);
        if (hoverTileX >= 0 && hoverTileY >= 0) {
            g.printf("TILE:(%3d,%3d)  FIRE:%d", (int)hoverTileX, (int)hoverTileY, (int)engine.getFirePop());
        } else {
            g.printf("CAM:(%3d,%3d)   1920x1080 1x", (int)camX, (int)camY);
        }
    }

    // 7. PNG Screenshot Button (x=1096..1172)
    const char* pngTxt = tileMgr.hasTileSheet() ? "PNG" : "PRC";
    uint16_t pngBg = hasSDCard ? 0x03E0 : 0x4208;
    drawHudButton(g, 1096, 8, 76, 40, pngTxt, pngBg, TCOL_WHITE, 0x8410);

    // 8. Speed Toggle Button (x=1182..1294)
    const char* spdTxt = (currentSpeed == SPEED_PAUSE) ? "PAUSE" :
                         (currentSpeed == SPEED_FAST)  ? "FAST"  : "NORM";
    uint16_t spdBg = (currentSpeed == SPEED_PAUSE) ? 0xA000 :
                     (currentSpeed == SPEED_FAST)  ? 0x03E0 : 0x2965;
    drawHudButton(g, 1182, 8, 112, 40, spdTxt, spdBg, TCOL_WHITE);

    // 9. Minimap Toggle Button (x=1304..1400)
    drawHudButton(g, 1304, 8, 96, 40, "MAP", showMinimap ? 0x04DF : 0x2965, TCOL_WHITE);

    // 10. SAVE Button (x=1410..1518)
    drawHudButton(g, 1410, 8, 108, 40, "SAVE", 0x2965, TCOL_WHITE);

    // 11. LOAD Button (x=1528..1636)
    drawHudButton(g, 1528, 8, 108, 40, "LOAD", 0x2965, TCOL_WHITE);

    // 12. UNDO Button (x=1646..1754)
    bool canU = engine.canUndo();
    drawHudButton(g, 1646, 8, 108, 40, "UNDO",
                  canU ? 0x6283 : 0x2104,
                  canU ? TCOL_WHITE : 0x7BEF,
                  canU ? TCOL_WHITE : 0x4208);

    // 13. USB Mouse Status Badge (x=1764..1908)
    drawHudButton(g, 1764, 8, 144, 40,
                  mouseState.connected ? "USB:OK" : "USB:--",
                  mouseState.connected ? 0x03E0 : 0x4208,
                  TCOL_WHITE, 0x8410);

    if (present) {
        presentRect(0, 0, SCREEN_W, HUD_H);
    }
}

// -----------------------------------------------------------------------------
// UI Renderer: Left Tool Palette (160 x 1024, 16 tools x 64px)
// -----------------------------------------------------------------------------
void renderToolbar(bool present) {
    LovyanGFX& g = canvas();

    g.fillRect(0, HUD_H, TOOLBAR_W, VIEW_H, 0x1082);
    g.drawFastVLine(TOOLBAR_W - 1, HUD_H, VIEW_H, 0x52AA);

    for (int i = 0; i < NUM_TOOLS; i++) {
        int by = HUD_H + i * TOOL_BTN_H;
        bool sel = (i == selectedToolIdx);
        uint16_t bg  = sel ? 0x3A6F : 0x2104;
        uint16_t bdr = sel ? 0xFFE0 : 0x4208;

        g.fillRect(4, by + 2, TOOLBAR_W - 9, TOOL_BTN_H - 4, bg);
        g.drawRect(4, by + 2, TOOLBAR_W - 9, TOOL_BTN_H - 4, bdr);
        if (sel) {
            g.drawRect(5, by + 3, TOOLBAR_W - 11, TOOL_BTN_H - 6, bdr);
        }

        g.fillRect(8, by + 6, 8, TOOL_BTN_H - 12, TOOLS[i].iconColor);

        g.setTextSize(2);
        g.setTextColor(TCOL_WHITE, bg);
        g.setCursor(22, by + 10);
        g.print(TOOLS[i].label);

        g.setTextColor(sel ? 0xFFE0 : 0xAD55, bg);
        g.setCursor(22, by + 36);
        g.print(TOOLS[i].cost);
    }

    if (present) {
        presentRect(0, HUD_H, TOOLBAR_W, VIEW_H);
    }
}

// -----------------------------------------------------------------------------
// Floating Minimap Window (3x scale: 366 x 336, offscreen PSRAM -> screenSprite)
// -----------------------------------------------------------------------------
static bool ensureMinimapSprites() {
    if (minimapSpritesReady) return true;

    minimapBaseSprite.setPsram(true);
    minimapBaseSprite.setColorDepth(16);
    if (!minimapBaseSprite.createSprite(MINIMAP_W, MINIMAP_H)) return false;

    minimapSprite.setPsram(true);
    minimapSprite.setColorDepth(16);
    if (!minimapSprite.createSprite(MINIMAP_W, MINIMAP_H)) {
        minimapBaseSprite.deleteSprite();
        return false;
    }

    minimapSpritesReady = true;
    minimapBaseDirty = true;
    return true;
}

static void drawMinimapHeaderBtn(int x, int w, const char* label, uint16_t bg) {
    minimapBaseSprite.fillRect(x, 4, w, 22, bg);
    minimapBaseSprite.drawRect(x, 4, w, 22, TCOL_WHITE);
    minimapBaseSprite.setTextSize(2);
    minimapBaseSprite.setTextColor(TCOL_WHITE, bg);
    int tx = x + (w - (int)strlen(label) * 12) / 2;
    minimapBaseSprite.setCursor(tx, 7);
    minimapBaseSprite.print(label);
}

static void rebuildMinimapBase() {
    minimapBaseSprite.fillScreen(0x0841);
    minimapBaseSprite.drawRect(0, 0, MINIMAP_W, MINIMAP_H, TCOL_WHITE);
    minimapBaseSprite.fillRect(1, 1, MINIMAP_W - 2, MINIMAP_HDR_H, 0x2965);

    const char* mapTitle = "RADAR";
    if (minimapMode == MINIMAP_TRAFFIC)        mapTitle = "TRAFFIC";
    else if (minimapMode == MINIMAP_POWER)     mapTitle = "POWER";
    else if (minimapMode == MINIMAP_POLLUTION) mapTitle = "POLLUTE";
    else if (minimapMode == MINIMAP_CRIME)     mapTitle = "CRIME";
    else if (minimapMode == MINIMAP_FIRE)      mapTitle = "FIRE";

    minimapBaseSprite.setTextSize(2);
    minimapBaseSprite.setTextColor(TCOL_WHITE, 0x2965);
    minimapBaseSprite.setCursor(8, 7);
    minimapBaseSprite.print(mapTitle);

    // 6-button header: [FIR][CRM][POL][TRF][PWR][X] (x=118..360, title ends <= 92)
    drawMinimapHeaderBtn(MINIMAP_W - 248, 42, "FIR", (minimapMode == MINIMAP_FIRE)      ? 0xD800 : 0x4208);
    drawMinimapHeaderBtn(MINIMAP_W - 204, 42, "CRM", (minimapMode == MINIMAP_CRIME)     ? 0xB800 : 0x4208);
    drawMinimapHeaderBtn(MINIMAP_W - 160, 42, "POL", (minimapMode == MINIMAP_POLLUTION) ? 0xA814 : 0x4208);
    drawMinimapHeaderBtn(MINIMAP_W - 116, 42, "TRF", (minimapMode == MINIMAP_TRAFFIC)   ? 0xD320 : 0x4208);
    drawMinimapHeaderBtn(MINIMAP_W - 72,  42, "PWR", (minimapMode == MINIMAP_POWER)     ? 0xC500 : 0x4208);

    // Close button [X]
    minimapBaseSprite.fillRect(MINIMAP_W - 28, 4, 22, 22, 0xE945);
    minimapBaseSprite.drawRect(MINIMAP_W - 28, 4, 22, 22, TCOL_WHITE);
    minimapBaseSprite.drawLine(MINIMAP_W - 23, 9,  MINIMAP_W - 11, 21, TCOL_WHITE);
    minimapBaseSprite.drawLine(MINIMAP_W - 11, 9,  MINIMAP_W - 23, 21, TCOL_WHITE);

    static uint16_t rowBuf[WORLD_X * MINIMAP_SCALE];
    for (int y = 0; y < WORLD_Y; y++) {
        for (int x = 0; x < WORLD_X; x++) {
            uint16_t raw = engine.getTileRaw(x, y);
            uint16_t tid = raw & TILE_MASK;
            uint16_t col = TCOL_DIRT;

            if (minimapMode == MINIMAP_TRAFFIC) {
                uint8_t trf = engine.getTrafficDensity(x, y);
                if (trf >= 192)      col = 0xF800;
                else if (trf >= 128) col = 0xFD20;
                else if (trf >= 64)  col = 0xFFE0;
                else if (trf > 0)    col = 0x07E0;
                else if (isWater(tid)) col = 0x08B2;
                else if (isRoad(tid) || isRail(tid)) col = 0x4208;
                else                 col = 0x10A2;
            } else if (minimapMode == MINIMAP_POLLUTION) {
                uint8_t pol = engine.getPollutionDensity(x, y);
                if (pol >= 160)      col = 0xF810;
                else if (pol >= 110) col = 0xF800;
                else if (pol >= 60)  col = 0xFD20;
                else if (pol >= 25)  col = 0xFFE0;
                else if (pol >= 8)   col = 0x87E0;
                else if (isWater(tid)) col = 0x08B2;
                else if (isRoad(tid) || isRail(tid)) col = 0x4208;
                else                 col = 0x10A2;
            } else if (minimapMode == MINIMAP_CRIME) {
                if (tid >= POLICESTBASE && tid < POLICESTBASE + 9) {
                    col = 0x05FF;
                } else {
                    uint8_t crm = engine.getCrimeDensity(x, y);
                    if (crm >= 180)      col = 0xF810;
                    else if (crm >= 130) col = 0xF800;
                    else if (crm >= 80)  col = 0xFD20;
                    else if (crm >= 40)  col = 0xFFE0;
                    else if (crm >= 10)  col = 0x87E0;
                    else if (isWater(tid)) col = 0x08B2;
                    else if (engine.getPoliceCoverage(x, y) >= 40) col = 0x0190;
                    else if (isRoad(tid) || isRail(tid)) col = 0x4208;
                    else                 col = 0x10A2;
                }
            } else if (minimapMode == MINIMAP_FIRE) {
                if (tid >= FIREBASE && tid <= LASTFIRE) {
                    col = unpoweredBlinkOn ? 0xFFE0 : 0xF800;
                } else if (tid >= FIRESTBASE && tid < FIRESTBASE + 9) {
                    col = 0xF800;
                } else if (isWater(tid)) {
                    col = 0x08B2;
                } else {
                    uint8_t cov = engine.getFireCoverage(x, y);
                    if (cov > 100)       col = 0x07E0;
                    else if (cov > 20)   col = 0x05B0;
                    else if (cov > 0)    col = 0x02F4;
                    else if ((raw & BURNBIT) && tid >= ROADBASE) col = 0x38A0;
                    else if (isRoad(tid) || isRail(tid)) col = 0x4208;
                    else                 col = 0x10A2;
                }
            } else if (minimapMode == MINIMAP_POWER) {
                bool isPwr = (raw & PWRBIT) != 0;
                bool isZ   = (raw & ZONEBIT) != 0;
                bool isZoneTile = isResidential(raw) || isCommercial(raw) || isIndustrial(raw) ||
                                  isIndSmoke(raw) || isSpecialZone(raw) ||
                                  (tid >= COALSMOKE1 && tid <= LASTCOALSMOKE) ||
                                  (tid >= NUKESWIRL1 && tid <= LASTNUKESWIRL) ||
                                  (tid >= RADAR0 && tid <= LASTRADAR) ||
                                  (tid >= FOOTBALLGAME1 && tid <= LASTFOOTBALL);
                if (isZ && !isPwr) {
                    col = unpoweredBlinkOn ? 0xFFE0 : 0x05FF;
                } else if (isZoneTile) {
                    if (isPwr) {
                        bool isPlant = (tid >= COALBASE && tid <= LASTPOWERPLANT) ||
                                       (tid >= NUCLEARBASE && tid <= LASTZONE);
                        col = isPlant ? 0xF800 : 0xFA20;
                    } else {
                        col = 0x05FF;
                    }
                } else if (isWire(raw)) {
                    col = isPwr ? 0xFFE0 : 0x035F;
                } else if (isWater(tid)) {
                    col = 0x08B2;
                } else if (isRoad(tid) || isRail(tid)) {
                    col = 0x4208;
                } else {
                    col = 0x10A2;
                }
            } else {
                if (isWater(tid)) col = TCOL_WATER;
                else if (isTree(tid)) col = TCOL_TREE_DARK;
                else if (isPark(tid)) col = TCOL_PARK_GREEN;
                else if (isRoad(tid)) col = TCOL_ROAD;
                else if (isWire(tid)) col = TCOL_WIRE_SPARK;
                else if (isRail(tid)) col = TCOL_RAIL_STEEL;
                else if (isResidential(tid)) col = TCOL_RES_ROOF;
                else if (isCommercial(tid)) col = TCOL_COM_WALL;
                else if (isIndustrial(tid) || isIndSmoke(tid)) col = TCOL_IND_BRICK;
                else if ((tid >= COALBASE && tid < COALBASE + 16) || (tid >= COALSMOKE1 && tid <= LASTCOALSMOKE)) col = TCOL_COAL_DARK;
                else if ((tid >= NUCLEARBASE && tid < NUCLEARBASE + 16) || (tid >= NUKESWIRL1 && tid <= LASTNUKESWIRL)) col = TCOL_NUC_DOME;
                else if (tid >= FIRESTBASE && tid < FIRESTBASE + 9) col = TCOL_FIRE_RED;
                else if (tid >= POLICESTBASE && tid < POLICESTBASE + 9) col = TCOL_POLICE_BLUE;
                else if ((tid >= STADIUMBASE && tid < FULLSTADIUMBASE + 16) || (tid >= FOOTBALLGAME1 && tid <= LASTFOOTBALL)) col = 0x2423;
                else if (tid >= PORTBASE && tid < PORTBASE + 16) col = 0x6325;
                else if ((tid >= AIRPORTBASE && tid < AIRPORTBASE + 36) || (tid >= RADAR0 && tid <= LASTRADAR)) col = TCOL_ROAD;
                else if (tid >= FIREBASE && tid <= LASTFIRE) col = TCOL_FLAME;
                else if (tid >= RUBBLE && tid <= LASTRUBBLE) col = TCOL_RUBBLE;
            }

            rowBuf[x * 3]     = col;
            rowBuf[x * 3 + 1] = col;
            rowBuf[x * 3 + 2] = col;
        }
        int py = MINIMAP_MAP_OY + (y * MINIMAP_SCALE);
        for (int r = 0; r < MINIMAP_SCALE; r++) {
            minimapBaseSprite.pushImage(MINIMAP_MAP_OX, py + r,
                                        WORLD_X * MINIMAP_SCALE, 1,
                                        (const lgfx::rgb565_t*)rowBuf);
        }
    }

    minimapBaseDirty = false;
}

void renderMinimap(bool forceRebuildBase, bool present) {
    if (!showMinimap) return;
    if (!ensureMinimapSprites()) return;

    if (forceRebuildBase || minimapBaseDirty) {
        rebuildMinimapBase();
    }

    const void* baseBuf = minimapBaseSprite.getBuffer();
    void*       compBuf = minimapSprite.getBuffer();
    if (baseBuf && compBuf) {
        memcpy(compBuf, baseBuf, (size_t)MINIMAP_W * (size_t)MINIMAP_H * sizeof(uint16_t));
    } else {
        minimapBaseSprite.pushSprite(&minimapSprite, 0, 0);
    }

    const SimSprite* spList = engine.getSprites();
    for (int i = 0; i < engine.getMaxSprites(); i++) {
        const SimSprite& s = spList[i];
        if (s.frame == 0) continue;
        int sx = MINIMAP_MAP_OX + ((int)(s.x >> 4) * MINIMAP_SCALE);
        int sy = MINIMAP_MAP_OY + ((int)(s.y >> 4) * MINIMAP_SCALE);
        uint16_t scol = TCOL_WHITE;
        if (s.type == SPRITE_MONSTER)        scol = 0x07E0;
        else if (s.type == SPRITE_TORNADO)   scol = 0x07FF;
        else if (s.type == SPRITE_EXPLOSION) scol = 0xF800;
        else if (s.type == SPRITE_AIRPLANE)  scol = 0xFFE0;
        else if (s.type == SPRITE_BUS)       scol = 0xFEA0;
        minimapSprite.fillRect(sx, sy, 4, 4, scol);
    }

    int vx = MINIMAP_MAP_OX + camX * MINIMAP_SCALE;
    int vy = MINIMAP_MAP_OY + camY * MINIMAP_SCALE;
    int vw = VIEW_TILES_X * MINIMAP_SCALE;
    int vh = VIEW_TILES_Y * MINIMAP_SCALE;
    minimapSprite.drawRect(vx, vy, vw, vh, TCOL_WHITE);
    minimapSprite.drawRect(vx + 1, vy + 1, vw - 2, vh - 2, 0xFFE0);

    // Composite into clean screenSprite (zero flicker over viewport & cursor)
    if (screenSpriteReady) {
        minimapSprite.pushSprite(&screenSprite, MINIMAP_X, MINIMAP_Y);
        if (present) {
            presentRect(MINIMAP_X, MINIMAP_Y, MINIMAP_W, MINIMAP_H);
        }
    } else {
        lcd.startWrite();
        minimapSprite.pushSprite(MINIMAP_X, MINIMAP_Y);
        lcd.endWrite();
    }
}

// -----------------------------------------------------------------------------
// Viewport Renderer (1760 x 1024 directly into clean screenSprite -> atomic push)
// Includes minimap compositing before present so minimap + cursor never flicker!
// -----------------------------------------------------------------------------
void renderViewport(bool present) {
    if (screenSpriteReady) {
        // 1. Render all 110 x 64 tiles into screenSprite via fast PSRAM memcpy
        for (int ty = 0; ty < VIEW_TILES_Y; ty++) {
            int wy = camY + ty;
            int py = VIEW_Y + ty * TILE_SZ;
            for (int tx = 0; tx < VIEW_TILES_X; tx++) {
                int wx = camX + tx;
                uint16_t raw = engine.getTileRaw(wx, wy);
                tileMgr.drawTileFast(screenSprite, VIEW_X + tx * TILE_SZ, py, raw, unpoweredBlinkOn);
            }
        }

        // 2. Overlay dynamic sprites onto screenSprite clipped to viewport
        spriteMgr.drawAllSprites(screenSprite, engine.getSprites(), engine.getMaxSprites(),
                                 camX, camY, VIEW_X, VIEW_Y, VIEW_W, VIEW_H);

        // 3. Composite floating minimap into screenSprite BEFORE presenting (zero flicker!)
        if (showMinimap) {
            renderMinimap(false, false);
        }

        // 4. Push viewport (with minimap + cursor already baked in) in ONE atomic blit
        if (present) {
            presentRect(VIEW_X, VIEW_Y, VIEW_W, VIEW_H);
        }
    } else {
        lcd.startWrite();
        for (int ty = 0; ty < VIEW_TILES_Y; ty++) {
            int wy = camY + ty;
            int py = VIEW_Y + ty * TILE_SZ;
            for (int tx = 0; tx < VIEW_TILES_X; tx++) {
                int wx = camX + tx;
                uint16_t raw = engine.getTileRaw(wx, wy);
                tileMgr.drawTile(lcd, VIEW_X + tx * TILE_SZ, py, raw, unpoweredBlinkOn);
            }
        }
        spriteMgr.drawAllSprites(lcd, engine.getSprites(), engine.getMaxSprites(),
                                 camX, camY, VIEW_X, VIEW_Y, VIEW_W, VIEW_H);
        lcd.endWrite();
        if (showMinimap) renderMinimap(false, true);
    }
}

// -----------------------------------------------------------------------------
// Modal Dialog 1: Multi-File City LOAD Dialog (760 x 540, offscreen -> atomic push)
// -----------------------------------------------------------------------------
static void drawModalBtn(LovyanGFX& g, int x, int y, int w, int h, const char* txt,
                         uint16_t bg, uint16_t fg, uint16_t border = TCOL_WHITE) {
    g.fillRect(x, y, w, h, bg);
    g.drawRect(x, y, w, h, border);
    g.setTextSize(2);
    g.setTextColor(fg, bg);
    int tx = x + (w - (int)strlen(txt) * 12) / 2;
    int ty = y + (h - 16) / 2;
    g.setCursor(tx, ty);
    g.print(txt);
}

static void renderLoadDialog() {
    LovyanGFX& g = canvas();

    g.fillRect(LOAD_DLG_X, LOAD_DLG_Y, LOAD_DLG_W, LOAD_DLG_H, 0x1082);
    g.drawRect(LOAD_DLG_X, LOAD_DLG_Y, LOAD_DLG_W, LOAD_DLG_H, TCOL_WHITE);
    g.drawRect(LOAD_DLG_X + 1, LOAD_DLG_Y + 1, LOAD_DLG_W - 2, LOAD_DLG_H - 2, 0x52AA);

    g.fillRect(LOAD_DLG_X + 2, LOAD_DLG_Y + 2, LOAD_DLG_W - 4, LOAD_HDR_H, 0x2965);
    g.setTextSize(2);
    g.setTextColor(TCOL_WHITE, 0x2965);
    g.setCursor(LOAD_DLG_X + 16, LOAD_DLG_Y + 14);
    g.printf("LOAD CITY (%s) [%d files]", hasSDCard ? "SDIO" : "FLASH", loadFileCount);

    drawModalBtn(g, LOAD_DLG_X + LOAD_DLG_W - 46, LOAD_DLG_Y + 6, 38, 34, "X", 0xE945, TCOL_WHITE);

    int totalPages = (loadFileCount + LOAD_ROWS_PER_PAGE - 1) / LOAD_ROWS_PER_PAGE;
    if (totalPages < 1) totalPages = 1;
    if (loadPage >= totalPages) loadPage = totalPages - 1;
    if (loadPage < 0) loadPage = 0;

    if (loadFileCount == 0) {
        g.setTextSize(2);
        g.setTextColor(0xFD20, 0x1082);
        g.setCursor(LOAD_DLG_X + 120, LOAD_LIST_Y + 120);
        g.print("No .cty files found.");
        g.setTextColor(0xAD55, 0x1082);
        g.setCursor(LOAD_DLG_X + 120, LOAD_LIST_Y + 160);
        g.print("Put .cty in / or /cities on SD.");
    } else {
        int startIdx = loadPage * LOAD_ROWS_PER_PAGE;
        for (int row = 0; row < LOAD_ROWS_PER_PAGE; row++) {
            int idx = startIdx + row;
            int ry  = LOAD_LIST_Y + row * LOAD_ROW_H;
            if (idx >= loadFileCount) break;

            const LoadFileEntry& e = loadFiles[idx];
            bool sel = (idx == loadSelectedIdx);
            uint16_t rowBg  = sel ? 0x3A6F : ((row & 1) ? 0x18C3 : 0x1082);
            uint16_t rowBdr = sel ? 0xFFE0 : 0x3186;

            g.fillRect(LOAD_DLG_X + 16, ry, LOAD_DLG_W - 32, LOAD_ROW_H - 6, rowBg);
            g.drawRect(LOAD_DLG_X + 16, ry, LOAD_DLG_W - 32, LOAD_ROW_H - 6, rowBdr);

            g.setTextSize(2);
            g.setTextColor(e.validSize ? TCOL_WHITE : 0xFD20, rowBg);
            g.setCursor(LOAD_DLG_X + 28, ry + 14);
            char clipped[42];
            snprintf(clipped, sizeof(clipped), "%.40s", e.label);
            g.print(clipped);

            g.setTextColor(e.validSize ? 0x5FE0 : 0xF800, rowBg);
            g.setCursor(LOAD_DLG_X + LOAD_DLG_W - 190, ry + 14);
            g.printf("%lu B", (unsigned long)e.size);
        }
    }

    g.drawFastHLine(LOAD_DLG_X + 16, LOAD_FOOTER_Y - 10, LOAD_DLG_W - 32, 0x52AA);
    drawModalBtn(g, LOAD_DLG_X + 16,  LOAD_FOOTER_Y, 100, 44, "< PREV", (loadPage > 0) ? 0x2965 : 0x2104,
                 (loadPage > 0) ? TCOL_WHITE : 0x7BEF);
    drawModalBtn(g, LOAD_DLG_X + 126, LOAD_FOOTER_Y, 100, 44, "NEXT >", (loadPage + 1 < totalPages) ? 0x2965 : 0x2104,
                 (loadPage + 1 < totalPages) ? TCOL_WHITE : 0x7BEF);

    g.setTextSize(2);
    g.setTextColor(0xAD55, 0x1082);
    g.setCursor(LOAD_DLG_X + 244, LOAD_FOOTER_Y + 14);
    g.printf("PAGE %d/%d", loadPage + 1, totalPages);

    drawModalBtn(g, LOAD_DLG_X + LOAD_DLG_W - 280, LOAD_FOOTER_Y, 120, 44, "CANCEL", 0x4208, TCOL_WHITE);
    bool canLoad = (loadSelectedIdx >= 0 && loadSelectedIdx < loadFileCount && loadFiles[loadSelectedIdx].validSize);
    drawModalBtn(g, LOAD_DLG_X + LOAD_DLG_W - 146, LOAD_FOOTER_Y, 130, 44, "LOAD",
                 canLoad ? 0x03E0 : 0x2104, canLoad ? TCOL_WHITE : 0x7BEF);

    presentRect(LOAD_DLG_X, LOAD_DLG_Y, LOAD_DLG_W, LOAD_DLG_H);
}

void openLoadDialog() {
    scanCityFiles();
    showLoadDialog = true;
    renderLoadDialog();
}

static void closeLoadDialog() {
    showLoadDialog = false;
    renderHUD(false);
    renderToolbar(false);
    renderViewport(false);
    presentRect(0, 0, SCREEN_W, SCREEN_H);
}

static void handleLoadDialogClick(int16_t mx, int16_t my) {
    if (mx < LOAD_DLG_X || mx > LOAD_DLG_X + LOAD_DLG_W ||
        my < LOAD_DLG_Y || my > LOAD_DLG_Y + LOAD_DLG_H) {
        closeLoadDialog();
        return;
    }
    if (mx >= LOAD_DLG_X + LOAD_DLG_W - 50 && my <= LOAD_DLG_Y + LOAD_HDR_H + 4) {
        closeLoadDialog();
        return;
    }

    int totalPages = (loadFileCount + LOAD_ROWS_PER_PAGE - 1) / LOAD_ROWS_PER_PAGE;
    if (totalPages < 1) totalPages = 1;

    if (my >= LOAD_LIST_Y && my < LOAD_LIST_Y + LOAD_ROWS_PER_PAGE * LOAD_ROW_H &&
        mx >= LOAD_DLG_X + 16 && mx <= LOAD_DLG_X + LOAD_DLG_W - 16) {
        int row = (my - LOAD_LIST_Y) / LOAD_ROW_H;
        int idx = loadPage * LOAD_ROWS_PER_PAGE + row;
        if (idx >= 0 && idx < loadFileCount) {
            loadSelectedIdx = idx;
            renderLoadDialog();
        }
        return;
    }

    if (my >= LOAD_FOOTER_Y && my <= LOAD_FOOTER_Y + 44) {
        if (mx >= LOAD_DLG_X + 16 && mx <= LOAD_DLG_X + 116) {
            if (loadPage > 0) { loadPage--; renderLoadDialog(); }
            return;
        }
        if (mx >= LOAD_DLG_X + 126 && mx <= LOAD_DLG_X + 226) {
            if (loadPage + 1 < totalPages) { loadPage++; renderLoadDialog(); }
            return;
        }
        if (mx >= LOAD_DLG_X + LOAD_DLG_W - 280 && mx <= LOAD_DLG_X + LOAD_DLG_W - 160) {
            closeLoadDialog();
            return;
        }
        if (mx >= LOAD_DLG_X + LOAD_DLG_W - 146 && mx <= LOAD_DLG_X + LOAD_DLG_W - 16) {
            if (loadSelectedIdx >= 0 && loadSelectedIdx < loadFileCount && loadFiles[loadSelectedIdx].validSize) {
                const char* path = loadFiles[loadSelectedIdx].path;
                bool ok = engine.loadCity(getActiveFS(), path);
                Serial.printf("[LOAD] %s -> %s\n", path, ok ? "OK" : "FAIL");
                minimapBaseDirty = true;
                lastBuiltTileX = -1;
                lastBuiltTileY = -1;
                closeLoadDialog();
            }
            return;
        }
    }
}

// -----------------------------------------------------------------------------
// Modal Dialog 2: Annual / Interactive CITY BUDGET Dialog (760 x 560)
// -----------------------------------------------------------------------------
static void renderBudgetDialog() {
    LovyanGFX& g = canvas();
    engine.previewBudget();
    const CityStats& s = engine.getStats();
    BudgetSummary b    = engine.getBudgetSummary();

    g.fillRect(BDG_DLG_X, BDG_DLG_Y, BDG_DLG_W, BDG_DLG_H, 0x1082);
    g.drawRect(BDG_DLG_X, BDG_DLG_Y, BDG_DLG_W, BDG_DLG_H, TCOL_WHITE);
    g.drawRect(BDG_DLG_X + 1, BDG_DLG_Y + 1, BDG_DLG_W - 2, BDG_DLG_H - 2, 0x52AA);

    g.fillRect(BDG_DLG_X + 2, BDG_DLG_Y + 2, BDG_DLG_W - 4, BDG_HDR_H, 0x2965);
    g.setTextSize(2);
    g.setTextColor(TCOL_WHITE, 0x2965);
    g.setCursor(BDG_DLG_X + 16, BDG_DLG_Y + 14);
    g.printf("CITY BUDGET  -  YEAR %u%s", (unsigned)s.year, b.budgetPending ? " [ANNUAL]" : "");

    drawModalBtn(g, BDG_DLG_X + BDG_DLG_W - 46, BDG_DLG_Y + 6, 38, 34, "X", 0xE945, TCOL_WHITE);

    g.setTextSize(2);
    g.setTextColor(0xFFE0, 0x1082);
    g.setCursor(BDG_DLG_X + 24, BDG_TAX_Y + 12);
    g.print("TAX RATE");
    drawModalBtn(g, BDG_DLG_X + 200, BDG_TAX_Y, 54, 42, "-", 0x2965, TCOL_WHITE);
    g.setTextColor(TCOL_WHITE, 0x1082);
    g.setCursor(BDG_DLG_X + 270, BDG_TAX_Y + 12);
    g.printf("%2d%%", (int)s.cityTax);
    drawModalBtn(g, BDG_DLG_X + 330, BDG_TAX_Y, 54, 42, "+", 0x2965, TCOL_WHITE);
    g.setTextColor(0x5FE0, 0x1082);
    g.setCursor(BDG_DLG_X + 410, BDG_TAX_Y + 12);
    g.printf("TAX REV: +$%ld", (long)b.taxFund);

    auto drawDeptRow = [&](int y, const char* name, int16_t pct, int32_t fund, int32_t spend) {
        g.setTextSize(2);
        g.setTextColor(TCOL_WHITE, 0x1082);
        g.setCursor(BDG_DLG_X + 24, y + 12);
        g.print(name);
        drawModalBtn(g, BDG_DLG_X + 200, y, 54, 42, "-10", 0x2965, TCOL_WHITE);
        g.setTextColor(0xFFE0, 0x1082);
        g.setCursor(BDG_DLG_X + 264, y + 12);
        g.printf("%3d%%", (int)pct);
        drawModalBtn(g, BDG_DLG_X + 330, y, 54, 42, "+10", 0x2965, TCOL_WHITE);
        g.setTextColor(0xAD55, 0x1082);
        g.setCursor(BDG_DLG_X + 410, y + 12);
        g.printf("$%ld / $%ld", (long)spend, (long)fund);
    };
    drawDeptRow(BDG_ROW0_Y, "ROADS",  s.roadPercent,   b.roadFund,   b.roadSpend);
    drawDeptRow(BDG_ROW1_Y, "FIRE",   s.firePercent,   b.fireFund,   b.fireSpend);
    drawDeptRow(BDG_ROW2_Y, "POLICE", s.policePercent, b.policeFund, b.policeSpend);

    int32_t totalSpend     = b.roadSpend + b.fireSpend + b.policeSpend;
    int32_t projectedFunds = s.totalFunds + b.cashFlow;
    if (projectedFunds < 0) projectedFunds = 0;

    g.fillRect(BDG_DLG_X + 18, BDG_SUM_Y, BDG_DLG_W - 36, 156, 0x0841);
    g.drawRect(BDG_DLG_X + 18, BDG_SUM_Y, BDG_DLG_W - 36, 156, 0x52AA);

    g.setTextSize(2);
    g.setTextColor(0x5FE0, 0x0841);
    g.setCursor(BDG_DLG_X + 34, BDG_SUM_Y + 18);
    g.printf("Tax Revenue : +$%ld", (long)b.taxFund);

    g.setTextColor(0xFD20, 0x0841);
    g.setCursor(BDG_DLG_X + 34, BDG_SUM_Y + 50);
    g.printf("Total Spend : -$%ld", (long)totalSpend);

    uint16_t cfCol = (b.cashFlow >= 0) ? 0x5FE0 : 0xF800;
    g.setTextColor(cfCol, 0x0841);
    g.setCursor(BDG_DLG_X + 34, BDG_SUM_Y + 82);
    g.printf("Cash Flow   : %s$%ld", (b.cashFlow >= 0) ? "+" : "-",
             (long)(b.cashFlow >= 0 ? b.cashFlow : -b.cashFlow));

    g.setTextColor(TCOL_WHITE, 0x0841);
    g.setCursor(BDG_DLG_X + 34, BDG_SUM_Y + 118);
    g.printf("Funds: $%ld -> Next: $%ld", (long)s.totalFunds, (long)projectedFunds);

    g.setTextColor(0x9CD3, 0x0841);
    g.setCursor(BDG_DLG_X + 468, BDG_SUM_Y + 18);
    g.printf("Road Eff  :%3d%%", (int)((b.roadEffect * 100) / 32));
    g.setCursor(BDG_DLG_X + 468, BDG_SUM_Y + 50);
    g.printf("Fire Eff  :%3d%%", (int)(b.fireEffect / 10));
    g.setCursor(BDG_DLG_X + 468, BDG_SUM_Y + 82);
    g.printf("Police Eff:%3d%%", (int)(b.policeEffect / 10));

    g.drawFastHLine(BDG_DLG_X + 18, BDG_FTR_Y - 10, BDG_DLG_W - 36, 0x52AA);
    drawModalBtn(g, BDG_DLG_X + 18, BDG_FTR_Y, 260, 44,
                 b.autoBudget ? "AUTO BUDGET: ON" : "AUTO BUDGET: OFF",
                 b.autoBudget ? 0x03E0 : 0x4208, TCOL_WHITE);
    drawModalBtn(g, BDG_DLG_X + BDG_DLG_W - 218, BDG_FTR_Y, 200, 44,
                 b.budgetPending ? "ACCEPT & GO" : "OK / CLOSE",
                 0x03E0, TCOL_WHITE);

    presentRect(BDG_DLG_X, BDG_DLG_Y, BDG_DLG_W, BDG_DLG_H);
}

void openBudgetDialog() {
    engine.previewBudget();
    showBudgetDialog = true;
    renderBudgetDialog();
}

static void closeBudgetDialog() {
    if (engine.isBudgetPending()) {
        engine.commitPendingBudget();
    }
    showBudgetDialog = false;
    renderHUD(false);
    renderToolbar(false);
    renderViewport(false);
    presentRect(0, 0, SCREEN_W, SCREEN_H);
}

static void handleBudgetDialogClick(int16_t mx, int16_t my) {
    if (mx < BDG_DLG_X || mx > BDG_DLG_X + BDG_DLG_W ||
        my < BDG_DLG_Y || my > BDG_DLG_Y + BDG_DLG_H) {
        closeBudgetDialog();
        return;
    }
    if (mx >= BDG_DLG_X + BDG_DLG_W - 50 && my <= BDG_DLG_Y + BDG_HDR_H + 4) {
        closeBudgetDialog();
        return;
    }

    const CityStats& s = engine.getStats();

    if (my >= BDG_TAX_Y && my <= BDG_TAX_Y + 42) {
        if (mx >= BDG_DLG_X + 200 && mx <= BDG_DLG_X + 254) {
            engine.setTaxRate(s.cityTax - 1);
            renderBudgetDialog();
            return;
        }
        if (mx >= BDG_DLG_X + 330 && mx <= BDG_DLG_X + 384) {
            engine.setTaxRate(s.cityTax + 1);
            renderBudgetDialog();
            return;
        }
    }

    int16_t rPct = s.roadPercent;
    int16_t pPct = s.policePercent;
    int16_t fPct = s.firePercent;
    bool changed = false;

    if (my >= BDG_ROW0_Y && my <= BDG_ROW0_Y + 42) {
        if (mx >= BDG_DLG_X + 200 && mx <= BDG_DLG_X + 254)      { rPct -= 10; changed = true; }
        else if (mx >= BDG_DLG_X + 330 && mx <= BDG_DLG_X + 384) { rPct += 10; changed = true; }
    } else if (my >= BDG_ROW1_Y && my <= BDG_ROW1_Y + 42) {
        if (mx >= BDG_DLG_X + 200 && mx <= BDG_DLG_X + 254)      { fPct -= 10; changed = true; }
        else if (mx >= BDG_DLG_X + 330 && mx <= BDG_DLG_X + 384) { fPct += 10; changed = true; }
    } else if (my >= BDG_ROW2_Y && my <= BDG_ROW2_Y + 42) {
        if (mx >= BDG_DLG_X + 200 && mx <= BDG_DLG_X + 254)      { pPct -= 10; changed = true; }
        else if (mx >= BDG_DLG_X + 330 && mx <= BDG_DLG_X + 384) { pPct += 10; changed = true; }
    }

    if (changed) {
        engine.setBudget(rPct, pPct, fPct);
        renderBudgetDialog();
        return;
    }

    if (my >= BDG_FTR_Y && my <= BDG_FTR_Y + 44) {
        if (mx >= BDG_DLG_X + 18 && mx <= BDG_DLG_X + 278) {
            engine.setAutoBudget(!engine.getAutoBudget());
            renderBudgetDialog();
            return;
        }
        if (mx >= BDG_DLG_X + BDG_DLG_W - 218 && mx <= BDG_DLG_X + BDG_DLG_W - 18) {
            closeBudgetDialog();
            return;
        }
    }
}

// -----------------------------------------------------------------------------
// PNG Screenshot Capture to MicroSD (SD_MMC only, directly from clean screenSprite)
// -----------------------------------------------------------------------------
static void showScreenshotBadge(const char* txt, uint16_t bg, uint16_t fg) {
    drawHudButton(canvas(), 1096, 8, 76, 40, txt, bg, fg, 0x8410);
    presentRect(1096, 8, 76, 40);
}

static bool saveScreenshotToSD() {
    if (!hasSDCard) {
        Serial.println("[Screenshot] MicroSD (SD_MMC) is not mounted (SD-only).");
        showScreenshotBadge("NSD", 0xE945, TCOL_WHITE);
        delay(350);
        renderHUD();
        return false;
    }

    if (!SD_MMC.exists("/screenshots")) {
        SD_MMC.mkdir("/screenshots");
    }

    static uint16_t nextShotNum = 1;
    char path[48];
    bool foundSlot = false;
    while (nextShotNum <= 9999) {
        snprintf(path, sizeof(path), "/screenshots/shot_%04u.png", (unsigned)nextShotNum);
        if (!SD_MMC.exists(path)) {
            foundSlot = true;
            break;
        }
        nextShotNum++;
    }
    if (!foundSlot) {
        showScreenshotBadge("FUL", 0xE945, TCOL_WHITE);
        delay(350);
        renderHUD();
        return false;
    }

    // Capture directly from clean cursor-free PSRAM screenSprite (zero flicker!)
    uint32_t t0 = millis();
    size_t pngLen = 0;
    uint8_t* pngData = screenSpriteReady
        ? (uint8_t*)screenSprite.createPng(&pngLen, 0, 0, SCREEN_W, SCREEN_H)
        : (uint8_t*)lcd.createPng(&pngLen, 0, 0, lcd.width(), lcd.height());

    if (!pngData || pngLen == 0) {
        Serial.println("[Screenshot] createPng() failed (insufficient PSRAM/heap).");
        if (pngData) free(pngData);
        showScreenshotBadge("ERR", 0xE945, TCOL_WHITE);
        delay(350);
        renderHUD();
        return false;
    }

    showScreenshotBadge("SAV", 0x04DF, TCOL_WHITE);

    bool ok = false;
    fs::File file = SD_MMC.open(path, FILE_WRITE);
    if (file) {
        size_t written = 0;
        while (written < pngLen) {
            size_t chunk = pngLen - written;
            if (chunk > 8192) chunk = 8192;
            size_t n = file.write(pngData + written, chunk);
            if (n == 0) break;
            written += n;
        }
        file.close();
        ok = (written == pngLen);
    }

    free(pngData);

    uint32_t elapsed = millis() - t0;
    if (ok) {
        Serial.printf("[Screenshot] Saved %s (%u bytes in %lu ms)\n",
                      path, (unsigned)pngLen, (unsigned long)elapsed);
        nextShotNum++;
        showScreenshotBadge("OK!", 0x03E0, TCOL_WHITE);
    } else {
        Serial.printf("[Screenshot] Failed writing %s\n", path);
        showScreenshotBadge("ERR", 0xE945, TCOL_WHITE);
    }

    delay(350);
    renderHUD();
    return ok;
}

// -----------------------------------------------------------------------------
// Mouse Input Processing (Desktop-Style Left Build/Click + Right Pan + Wheel)
// -----------------------------------------------------------------------------
static bool isOverMinimap(int16_t mx, int16_t my) {
    return showMinimap &&
           mx >= MINIMAP_X && mx < MINIMAP_X + MINIMAP_W &&
           my >= MINIMAP_Y && my < MINIMAP_Y + MINIMAP_H;
}

static void handleMouseInput(const MouseState& ms) {
    int16_t mx = ms.x;
    int16_t my = ms.y;

    // 1. Present cursor movement via single atomic Union-Rect blit (capped ~60Hz, immediate on click)
    static uint32_t lastCursorBlitMs = 0;
    uint32_t nowMs = millis();
    bool posDirty = (mx != usbMouse.getPresentedX() || my != usbMouse.getPresentedY());
    if (screenSpriteReady && posDirty &&
        (ms.leftPressed || ms.rightPressed || (nowMs - lastCursorBlitMs >= 16))) {
        lastCursorBlitMs = nowMs;
        usbMouse.presentCursorMove(screenSprite, lcd, mx, my);
    }

    // Connection badge refresh on first mouse report
    if (ms.connected != prevMouseConn) {
        prevMouseConn = ms.connected;
        renderHUD();
    }

    // 2. Modal Dialogs capture all clicks and wheel events
    if (showLoadDialog) {
        if (ms.wheelDelta != 0) {
            int totalPages = (loadFileCount + LOAD_ROWS_PER_PAGE - 1) / LOAD_ROWS_PER_PAGE;
            if (totalPages < 1) totalPages = 1;
            if (ms.wheelDelta > 0 && loadPage > 0) { loadPage--; renderLoadDialog(); }
            else if (ms.wheelDelta < 0 && loadPage + 1 < totalPages) { loadPage++; renderLoadDialog(); }
        }
        if (ms.leftPressed) {
            handleLoadDialogClick(mx, my);
        }
        return;
    }
    if (showBudgetDialog) {
        if (ms.leftPressed) {
            handleBudgetDialogClick(mx, my);
        }
        return;
    }

    // 3. Scroll Wheel cycles active tool
    if (ms.wheelDelta != 0) {
        int step = (ms.wheelDelta > 0) ? -1 : 1;
        selectedToolIdx = (selectedToolIdx + step + NUM_TOOLS) % NUM_TOOLS;
        renderToolbar();
    }

    // 4. Right-Button Drag pans camera from ANY tool!
    if (ms.rightPressed) {
        isRightPanning = true;
        panPrevX = mx;
        panPrevY = my;
    } else if (ms.rightReleased) {
        isRightPanning = false;
    } else if (isRightPanning && ms.rightDown && ms.moved) {
        int dx = (panPrevX - mx) / TILE_SZ;
        int dy = (panPrevY - my) / TILE_SZ;
        if (dx != 0 || dy != 0) {
            camX = constrain(camX + dx, 0, WORLD_X - VIEW_TILES_X);
            camY = constrain(camY + dy, 0, WORLD_Y - VIEW_TILES_Y);
            panPrevX = mx;
            panPrevY = my;
            renderViewport();
        }
    }

    // 5. Track cursor tile coordinates for clicks/drags & HUD readout (no viewport redraw on hover)
    hoverTileX = -1;
    hoverTileY = -1;
    if (mx >= VIEW_X && mx < VIEW_X + VIEW_W &&
        my >= VIEW_Y && my < VIEW_Y + VIEW_H &&
        !isOverMinimap(mx, my)) {
        hoverTileX = (int16_t)(camX + (mx - VIEW_X) / TILE_SZ);
        hoverTileY = (int16_t)(camY + (my - VIEW_Y) / TILE_SZ);
    }

    // 6. Left Release resets drag tracking
    if (ms.leftReleased) {
        isDraggingMap  = false;
        lastBuiltTileX = -1;
        lastBuiltTileY = -1;
    }

    if (!ms.leftDown && !ms.leftPressed) return;

    // 7. Click on Top HUD Bar
    if (my < HUD_H) {
        if (ms.leftPressed) {
            if (mx >= 602 && mx <= 710) {
                openBudgetDialog();
            } else if (mx >= 1096 && mx <= 1172) {
                saveScreenshotToSD();
            } else if (mx >= 1182 && mx <= 1294) {
                currentSpeed = (GameSpeed)((currentSpeed + 1) % 3);
                int16_t mSpeed = (currentSpeed == SPEED_PAUSE) ? 0 : (currentSpeed == SPEED_FAST ? 3 : 2);
                engine.setSimSpeed(mSpeed);
                renderHUD();
            } else if (mx >= 1304 && mx <= 1400) {
                showMinimap = !showMinimap;
                minimapBaseDirty = true;
                renderHUD();
                renderViewport();
            } else if (mx >= 1410 && mx <= 1518) {
                bool ok = engine.saveCity(getActiveFS(), "/city.cty");
                drawHudButton(canvas(), 1410, 8, 108, 40, ok ? "SAVED" : "ERR",
                              ok ? 0x03E0 : 0xE945, TCOL_WHITE);
                presentRect(1410, 8, 108, 40);
                delay(220);
                renderHUD();
            } else if (mx >= 1528 && mx <= 1636) {
                openLoadDialog();
            } else if (mx >= 1646 && mx <= 1754) {
                if (engine.undoLastAction()) {
                    lastBuiltTileX = -1;
                    lastBuiltTileY = -1;
                    minimapBaseDirty = true;
                    drawHudButton(canvas(), 1646, 8, 108, 40, "UNDONE", 0x03E0, TCOL_WHITE);
                    presentRect(1646, 8, 108, 40);
                    delay(150);
                    renderHUD();
                    renderViewport();
                }
            }
        }
        return;
    }

    // 8. Click on Left Toolbar
    if (mx < TOOLBAR_W) {
        if (ms.leftPressed) {
            int clickedIdx = (my - HUD_H) / TOOL_BTN_H;
            if (clickedIdx >= 0 && clickedIdx < NUM_TOOLS) {
                selectedToolIdx = clickedIdx;
                renderToolbar();
            }
        }
        return;
    }

    // 9. Click / Drag on Minimap Window
    if (isOverMinimap(mx, my)) {
        int relX = mx - MINIMAP_X;
        int relY = my - MINIMAP_Y;

        if (relY < MINIMAP_MAP_OY) {
            if (ms.leftPressed) {
                if (relX >= MINIMAP_W - 30) {
                    showMinimap = false;
                    renderHUD();
                    renderViewport();
                } else if (relX >= MINIMAP_W - 250 && relX < MINIMAP_W - 206) {
                    minimapMode = (minimapMode == MINIMAP_FIRE) ? MINIMAP_NORMAL : MINIMAP_FIRE;
                    minimapBaseDirty = true;
                    renderMinimap(true);
                } else if (relX >= MINIMAP_W - 206 && relX < MINIMAP_W - 162) {
                    minimapMode = (minimapMode == MINIMAP_CRIME) ? MINIMAP_NORMAL : MINIMAP_CRIME;
                    minimapBaseDirty = true;
                    renderMinimap(true);
                } else if (relX >= MINIMAP_W - 162 && relX < MINIMAP_W - 118) {
                    minimapMode = (minimapMode == MINIMAP_POLLUTION) ? MINIMAP_NORMAL : MINIMAP_POLLUTION;
                    minimapBaseDirty = true;
                    renderMinimap(true);
                } else if (relX >= MINIMAP_W - 118 && relX < MINIMAP_W - 74) {
                    minimapMode = (minimapMode == MINIMAP_TRAFFIC) ? MINIMAP_NORMAL : MINIMAP_TRAFFIC;
                    minimapBaseDirty = true;
                    renderMinimap(true);
                } else if (relX >= MINIMAP_W - 74 && relX < MINIMAP_W - 30) {
                    minimapMode = (minimapMode == MINIMAP_POWER) ? MINIMAP_NORMAL : MINIMAP_POWER;
                    minimapBaseDirty = true;
                    renderMinimap(true);
                }
            }
            return;
        }

        int mapTileX = (relX - MINIMAP_MAP_OX) / MINIMAP_SCALE;
        int mapTileY = (relY - MINIMAP_MAP_OY) / MINIMAP_SCALE;
        int16_t newCamX = constrain(mapTileX - (VIEW_TILES_X / 2), 0, WORLD_X - VIEW_TILES_X);
        int16_t newCamY = constrain(mapTileY - (VIEW_TILES_Y / 2), 0, WORLD_Y - VIEW_TILES_Y);
        if (newCamX != camX || newCamY != camY) {
            camX = newCamX;
            camY = newCamY;
            renderViewport();
        }
        return;
    }

    // 10. Left Click / Drag on Main Viewport
    SimTool tool = TOOLS[selectedToolIdx].tool;
    if (tool == TOOL_NONE) {
        if (ms.leftPressed) {
            isDraggingMap = true;
            panPrevX = mx;
            panPrevY = my;

            if (hoverTileX >= 0 && hoverTileY >= 0) {
                uint16_t t = engine.getTileRaw(hoverTileX, hoverTileY);
                Serial.printf("map %d %d %s%s%s%s%s%s 0x%04X id=%d\n",
                              (int)hoverTileY, (int)hoverTileX,
                              (t & PWRBIT)  ? "P" : "",
                              (t & ZONEBIT) ? "Z" : "",
                              (t & ANIMBIT) ? "A" : "",
                              (t & BULLBIT) ? "B" : "",
                              (t & BURNBIT) ? "F" : "",
                              (t & CONDBIT) ? "C" : "",
                              (unsigned)(t & 0xFF00), (int)(t & LOMASK));
            }
        } else if (isDraggingMap && ms.moved) {
            int dx = (panPrevX - mx) / TILE_SZ;
            int dy = (panPrevY - my) / TILE_SZ;
            if (dx != 0 || dy != 0) {
                camX = constrain(camX + dx, 0, WORLD_X - VIEW_TILES_X);
                camY = constrain(camY + dy, 0, WORLD_Y - VIEW_TILES_Y);
                panPrevX = mx;
                panPrevY = my;
                renderViewport();
            }
        }
    } else if (hoverTileX >= 0 && hoverTileX < WORLD_X &&
               hoverTileY >= 0 && hoverTileY < WORLD_Y) {
        if (hoverTileX != lastBuiltTileX || hoverTileY != lastBuiltTileY) {
            if (engine.buildTool(tool, hoverTileX, hoverTileY)) {
                lastBuiltTileX = hoverTileX;
                lastBuiltTileY = hoverTileY;
                minimapBaseDirty = true;
                renderHUD();
                renderViewport();
            }
        }
    }
}

// -----------------------------------------------------------------------------
// Advisor Message Callback (Serial + Brief HUD Toast)
// -----------------------------------------------------------------------------
static void onCityMessage(MessageNumber mesgNum, int16_t x, int16_t y,
                          bool picture, bool important) {
    static const char* const kMonths[12] = {
        "Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec"
    };
    const CityStats& s = engine.getStats();
    const char* text   = MicropolisEngine::getMessageText(mesgNum);
    (void)picture;

    snprintf(lastAdvisorMsg, sizeof(lastAdvisorMsg), "%s", text);
    lastAdvisorMs = millis();

    if (x >= 0 && y >= 0) {
        Serial.printf("[Micropolis %u %s] (#%d)%s %s @(%d,%d)\n",
                      (unsigned)s.year, kMonths[s.month % 12],
                      (int)mesgNum, important ? " [!]" : "", text,
                      (int)x, (int)y);
    } else {
        Serial.printf("[Micropolis %u %s] (#%d)%s %s\n",
                      (unsigned)s.year, kMonths[s.month % 12],
                      (int)mesgNum, important ? " [!]" : "", text);
    }
}

// -----------------------------------------------------------------------------
// Storage Init: SD_MMC 4-bit SDIO (with 1-bit fallback) + LittleFS
// -----------------------------------------------------------------------------
static void initStorageP4() {
    SD_MMC.setPins(P4_SD_CLK, P4_SD_CMD, P4_SD_D0, P4_SD_D1, P4_SD_D2, P4_SD_D3);
    if (SD_MMC.begin("/sdcard", false, false)) {
        hasSDCard = true;
        Serial.printf("[Storage] SD_MMC 4-bit Mounted (%llu MB)\n",
                      (unsigned long long)(SD_MMC.cardSize() / (1024ULL * 1024ULL)));
    } else if (SD_MMC.begin("/sdcard", true, false)) {
        hasSDCard = true;
        Serial.printf("[Storage] SD_MMC 1-bit Mounted (%llu MB)\n",
                      (unsigned long long)(SD_MMC.cardSize() / (1024ULL * 1024ULL)));
    } else {
        hasSDCard = false;
        Serial.println("[Storage] SD_MMC not mounted. Falling back to LittleFS.");
    }

    if (LittleFS.begin(true)) {
        Serial.println("[Storage] LittleFS Mounted");
    } else {
        Serial.println("[Storage] LittleFS Mount Failed");
    }
}

// -----------------------------------------------------------------------------
// Arduino Setup & Main Loop (Single-Threaded, 1920x1080 @ 30Hz HDMI, Plan B)
// -----------------------------------------------------------------------------
void setup() {
    Serial.begin(115200);
    delay(300);
    Serial.println("\n[Micropolis] Initializing M5 Unit PoE-P4 + Display Out (1920x1080 @ 30Hz)...");

    lcd.init();
    lcd.setColorDepth(16);
    lcd.fillScreen(TCOL_BLACK);

    // Splash Screen
    lcd.setTextSize(4);
    lcd.setTextColor(0x5FE0, TCOL_BLACK);
    lcd.setCursor(620, 440);
    lcd.print("MICROPOLIS ESP32-P4");
    lcd.setTextSize(2);
    lcd.setTextColor(TCOL_WHITE, TCOL_BLACK);
    lcd.setCursor(650, 510);
    lcd.print("M5 Unit PoE-P4 + Display Out (1920x1080 1x)");
    lcd.setCursor(740, 550);
    lcd.print("Initializing Storage, PSRAM & USB Mouse...");

    // Initialize Storage (SD_MMC + LittleFS)
    initStorageP4();

    // Load Official Micropolis PNG Assets into 32MB PSRAM (with procedural fallback)
    fs::FS* sdPtr = hasSDCard ? (fs::FS*)&SD_MMC : nullptr;
    tileMgr.init(lcd, sdPtr);
    spriteMgr.init(lcd, sdPtr);

    // Allocate Plan B Full-Screen 1920x1080 Clean Backbuffer in PSRAM (4.15 MB)
    ensureScreenSprite();

    // Initialize Simulation Engine
    engine.setMessageCallback(onCityMessage);
    engine.initNewCity((uint32_t)esp_random());

    // Initialize USB Host HID Mouse
    usbMouse.init(SCREEN_W, SCREEN_H);
    mouseState.x = SCREEN_W / 2;
    mouseState.y = SCREEN_H / 2;

    // Initial Full UI Render into screenSprite -> Single Atomic Cursor-Baked Blit
    renderHUD(false);
    renderToolbar(false);
    renderViewport(false);
    presentRect(0, 0, SCREEN_W, SCREEN_H);

    Serial.printf("[Micropolis] Ready! Free PSRAM: %u KB, View: %dx%d tiles (1x, Plan B Backbuffer)\n",
                  (unsigned)(ESP.getFreePsram() / 1024), VIEW_TILES_X, VIEW_TILES_Y);
}

void loop() {
    // 1. Poll USB Host Mouse at high rate (~125 Hz)
    usbMouse.poll(mouseState);
    handleMouseInput(mouseState);

    // Pause background simulation & redraws while modals are open
    if (showLoadDialog || showBudgetDialog) {
        delay(8);
        return;
    }

    uint32_t now = millis();

    // 2. Simulation Step Tick
    static uint32_t lastSimStep = 0;
    uint32_t simIntervalMs = (currentSpeed == SPEED_FAST) ? 40 : 125;
    if (currentSpeed != SPEED_PAUSE) {
        if (now - lastSimStep >= simIntervalMs) {
            lastSimStep = now;
            engine.simulateStep();
            if (engine.isBudgetPending()) {
                openBudgetDialog();
                return;
            }
        }
    } else {
        lastSimStep = now;
    }

    // 3. Sprite Movement Tick (~12.5 Hz normal / ~25 Hz fast)
    static uint32_t lastSpriteUpdate = 0;
    uint32_t spriteIntervalMs = (currentSpeed == SPEED_FAST) ? 40 : 80;
    bool spritesMoved = false;
    if (currentSpeed != SPEED_PAUSE) {
        if (now - lastSpriteUpdate >= spriteIntervalMs) {
            lastSpriteUpdate = now;
            bool hadSprites = engine.hasActiveSprites();
            engine.moveObjects();
            spritesMoved = hadSprites || engine.hasActiveSprites();
        }
    } else {
        lastSpriteUpdate = now;
    }

    // 4. Unpowered Zone / Active Fire Blink Toggle (~500ms half-period)
    bool blinkNow     = ((now / 500) & 1) != 0;
    bool blinkChanged = (blinkNow != unpoweredBlinkOn);
    if (blinkChanged) {
        unpoweredBlinkOn = blinkNow;
        if (showMinimap && (minimapMode == MINIMAP_POWER ||
                            (minimapMode == MINIMAP_FIRE && engine.getFirePop() > 0))) {
            minimapBaseDirty = true;
        }
    }

    // 5. Throttle Minimap Base Rebuild to 400ms while running
    static uint32_t lastMinimapBaseMs = 0;
    if (showMinimap && currentSpeed != SPEED_PAUSE && (now - lastMinimapBaseMs >= 400)) {
        lastMinimapBaseMs = now;
        minimapBaseDirty = true;
    }

    // 6. Periodic Tile Animation, Viewport & HUD Refresh (~5 Hz)
    static uint32_t lastFrameUpdate = 0;
    if (now - lastFrameUpdate >= 200) {
        lastFrameUpdate = now;
        if (currentSpeed != SPEED_PAUSE) {
            engine.animateTiles();
        }
        renderHUD();
        if (!isDraggingMap && !isRightPanning) {
            renderViewport();
        }
    } else if ((spritesMoved || blinkChanged) && !isDraggingMap && !isRightPanning) {
        if (blinkChanged && engine.getStats().powerShortage) {
            renderHUD();
        }
        renderViewport();
    }

    delay(8); // ~125 Hz USB mouse polling
}
