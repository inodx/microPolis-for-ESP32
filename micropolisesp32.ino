#include <Arduino.h>
#include <LittleFS.h>
#include <SD.h>
#include "lgfx_8048s043.h"
#include "micropolis_engine.h"
#include "cyd_tiles.h"
#include "cyd_sprites.h"
#include "tile_manager.h"
#include "sprite_manager.h"

// =============================================================================
// Micropolis CYD ESP32-8048S043 Edition
// Targeted for 4.3" 800x480 RGB IPS Display with Touchscreen Control
// Powered by LovyanGFX & Official tiles.png / sprites.png Asset Support
// =============================================================================

LGFX_8048S043 lcd;
MicropolisEngine engine;
TileManager tileMgr;
SpriteManager spriteMgr;

// Layout Geometry (800 x 480)
static constexpr int SCREEN_W     = 800;
static constexpr int SCREEN_H     = 480;
static constexpr int HUD_H        = 36;
static constexpr int TOOLBAR_W    = 124;
static constexpr int VIEW_X       = TOOLBAR_W;
static constexpr int VIEW_Y       = HUD_H;
static constexpr int VIEW_W       = SCREEN_W - TOOLBAR_W; // 676 px
static constexpr int VIEW_H       = SCREEN_H - HUD_H;     // 444 px

static constexpr int TILE_SZ      = 16;
static constexpr int VIEW_TILES_X = VIEW_W / TILE_SZ;     // 42 tiles (672 px)
static constexpr int VIEW_TILES_Y = VIEW_H / TILE_SZ;     // 27 tiles (432 px)

// Camera Viewport in Map Coordinates (0..120, 0..100)
int16_t camX = 40;
int16_t camY = 36;

// Plan B: Full-Screen 800x480 Offscreen PSRAM Backbuffer (768 KB out of 8 MB Octal PSRAM)
// Eliminates tile/sprite/minimap/HUD/modal flicker and accelerates tile drawing via drawTileFast().
LGFX_Sprite screenSprite(&lcd);
bool screenSpriteReady = false;

static bool ensureScreenSprite() {
    if (screenSpriteReady) return true;
    screenSprite.setPsram(true);
    screenSprite.setColorDepth(16);
    if (!screenSprite.createSprite(SCREEN_W, SCREEN_H)) {
        Serial.println("[Display] Failed to allocate 800x480 screenSprite in PSRAM; using direct draw.");
        return false;
    }
    screenSprite.fillScreen(TCOL_BLACK);
    screenSpriteReady = true;
    return true;
}

static inline LovyanGFX& canvas() {
    return screenSpriteReady ? (LovyanGFX&)screenSprite : (LovyanGFX&)lcd;
}

static void presentRect(int rx, int ry, int rw, int rh) {
    if (!screenSpriteReady) return;
    if (rx < 0) { rw += rx; rx = 0; }
    if (ry < 0) { rh += ry; ry = 0; }
    if (rx + rw > SCREEN_W) rw = SCREEN_W - rx;
    if (ry + rh > SCREEN_H) rh = SCREEN_H - ry;
    if (rw <= 0 || rh <= 0) return;

    lcd.startWrite();
    lcd.setClipRect(rx, ry, rw, rh);
    screenSprite.pushSprite(&lcd, 0, 0);
    lcd.clearClipRect();
    lcd.endWrite();
}

// Advisor Message Toast (brief bottom-left overlay on viewport)
char     lastAdvisorMsg[48] = "";
uint32_t lastAdvisorMs      = 0;

// Touch & Drag Tracking
bool isTouching = false;
int16_t prevTouchX = -1;
int16_t prevTouchY = -1;
int16_t lastBuiltTileX = -1;
int16_t lastBuiltTileY = -1;

// Minimap Window Geometry, Offscreen PSRAM Buffers & Unpowered Zone Blink
enum MinimapMode : uint8_t {
    MINIMAP_NORMAL    = 0,
    MINIMAP_TRAFFIC   = 1,
    MINIMAP_POWER     = 2,
    MINIMAP_POLLUTION = 3,
    MINIMAP_CRIME     = 4,
    MINIMAP_FIRE      = 5
};
static constexpr int MINIMAP_W      = 244; // 2px border + 240px map (120x2) + 2px border
static constexpr int MINIMAP_H      = 222; // 18px header + 2px gap + 200px map (100x2) + 2px border
static constexpr int MINIMAP_X      = 800 - MINIMAP_W - 8; // 548
static constexpr int MINIMAP_Y      = 480 - MINIMAP_H - 8; // 250
static constexpr int MINIMAP_HDR_H  = 18;
static constexpr int MINIMAP_MAP_OX = 2;
static constexpr int MINIMAP_MAP_OY = 20;

bool showMinimap = false;
MinimapMode minimapMode = MINIMAP_NORMAL;
bool unpoweredBlinkOn = false;

LGFX_Sprite minimapBaseSprite(&lcd); // Cached frame + header + terrain/overlay (PSRAM)
LGFX_Sprite minimapSprite(&lcd);     // Final compositing buffer pushed atomically (PSRAM)
bool minimapSpritesReady = false;
bool minimapBaseDirty = true;

// Speed Settings
enum GameSpeed { SPEED_PAUSE = 0, SPEED_NORMAL = 1, SPEED_FAST = 2 };
GameSpeed currentSpeed = SPEED_NORMAL;

// MicroSD Status
bool hasSDCard = false;

// LOAD File-Selection Modal Dialog State
static constexpr int MAX_LOAD_FILES = 32;
static constexpr int LOAD_ROWS_PER_PAGE = 8;
struct LoadFileEntry {
    char     path[64];
    char     label[44];
    uint32_t size;
    bool     validSize;
};
bool showLoadDialog = false;
LoadFileEntry loadFiles[MAX_LOAD_FILES];
int loadFileCount = 0;
int loadSelectedIdx = -1;
int loadPage = 0;

// Modal Dialog Geometry (centered on 800x480 screen)
static constexpr int LOAD_DLG_W = 480;
static constexpr int LOAD_DLG_H = 340;
static constexpr int LOAD_DLG_X = (800 - LOAD_DLG_W) / 2; // 160
static constexpr int LOAD_DLG_Y = (480 - LOAD_DLG_H) / 2; // 70
static constexpr int LOAD_HDR_H = 28;
static constexpr int LOAD_LIST_Y = LOAD_DLG_Y + LOAD_HDR_H + 6;
static constexpr int LOAD_ROW_H = 30;
static constexpr int LOAD_FOOTER_Y = LOAD_DLG_Y + LOAD_DLG_H - 42;

// BUDGET Modal Dialog State & Geometry (centered on 800x480 screen)
bool showBudgetDialog = false;
static constexpr int BDG_DLG_W = 480;
static constexpr int BDG_DLG_H = 356;
static constexpr int BDG_DLG_X = (800 - BDG_DLG_W) / 2; // 160
static constexpr int BDG_DLG_Y = (480 - BDG_DLG_H) / 2; // 62
static constexpr int BDG_HDR_H = 28;
static constexpr int BDG_TAX_Y = BDG_DLG_Y + 38;        // 100
static constexpr int BDG_ROW0_Y = BDG_DLG_Y + 78;       // 140 (Roads)
static constexpr int BDG_ROW1_Y = BDG_DLG_Y + 116;      // 178 (Fire)
static constexpr int BDG_ROW2_Y = BDG_DLG_Y + 154;      // 216 (Police)
static constexpr int BDG_SUM_Y  = BDG_DLG_Y + 198;      // 260 (Summary box, h=102)
static constexpr int BDG_FTR_Y  = BDG_DLG_Y + BDG_DLG_H - 42; // 376

static fs::FS& getActiveFS() {
    return hasSDCard ? (fs::FS&)SD : (fs::FS&)LittleFS;
}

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
                // Extract basename to skip hidden/AppleDouble files (e.g. ._city.cty)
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

                    // Deduplicate paths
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
    loadFileCount = 0;
    loadSelectedIdx = -1;
    loadPage = 0;

    fs::FS& fs = getActiveFS();
    scanCityDir(fs, "/");
    scanCityDir(fs, "/cities");

    // Alphabetical insertion sort (case-insensitive)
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

// Tool Palette Configuration
struct ToolButton {
    SimTool tool;
    const char* label;
    const char* cost;
    uint16_t iconColor;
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
const int NUM_TOOLS = sizeof(TOOLS) / sizeof(TOOLS[0]);
const int TOOL_BTN_H = (480 - HUD_H) / NUM_TOOLS; // 27 px per button (16 tools fit within 444 px)
int selectedToolIdx = 0; // Default to PAN

// Forward declarations for offscreen batched renders
void renderHUD(bool present = true);
void renderToolbar(bool present = true);
void renderViewport(bool present = true);
void renderMinimap(bool forceRebuildBase = false, bool present = true);

// -----------------------------------------------------------------------------
// UI Renderers (Offscreen screenSprite -> Atomic Clipped Push)
// -----------------------------------------------------------------------------

// Top Status Bar (HUD)
void renderHUD(bool present) {
    LovyanGFX& g = canvas();
    const CityStats& s = engine.getStats();

    g.fillRect(0, 0, SCREEN_W, HUD_H, 0x18C3);
    g.drawFastHLine(0, HUD_H - 1, SCREEN_W, 0x52AA);
    g.setTextSize(1);

    // Title
    g.setTextColor(0x5FE0, 0x18C3);
    g.setCursor(6, 10);
    g.print("MICROPOLIS ESP32");

    static const char* MONTHS[] = { "Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec" };
    g.setTextColor(TCOL_WHITE, 0x18C3);
    g.setCursor(104, 10);
    g.printf("%s %d", MONTHS[s.month % 12], s.year);

    // Funds
    g.setCursor(160, 10);
    g.setTextColor(0x5FE0, 0x18C3);
    g.printf("$%ld", (long)s.totalFunds);

    // Population
    g.setCursor(222, 10);
    g.setTextColor(TCOL_WHITE, 0x18C3);
    g.printf("Pop:%ld", (long)s.totalPop);

    // RCI Demand Meters (Center-zero baseline matching original Micropolis & P4 edition)
    int rciX = 296;
    g.setCursor(rciX, 10);
    g.print("RCI:");
    g.fillRect(rciX + 25, 6, 44, 22, 0x0841);
    g.drawRect(rciX + 25, 6, 44, 22, 0x4208);
    g.drawFastHLine(rciX + 26, 17, 42, 0x8410);

    int rBar = constrain((int)(s.resValve / 250), -8, 8);
    int cBar = constrain((int)(s.comValve / 187), -8, 8);
    int iBar = constrain((int)(s.indValve / 187), -8, 8);

    auto drawRciBar = [&](int bx, int val, uint16_t col) {
        if (val > 0)      g.fillRect(bx, 17 - val, 10, val, col);
        else if (val < 0) g.fillRect(bx, 18, 10, -val, col);
    };
    drawRciBar(rciX + 28, rBar, 0x5FE0);
    drawRciBar(rciX + 42, cBar, 0x4DDF);
    drawRciBar(rciX + 56, iBar, 0xFFE0);

    // Tileset / Screenshot Indicator (PNG vs PRC)
    if (tileMgr.hasTileSheet()) {
        g.fillRect(374, 8, 28, 18, hasSDCard ? 0x03E0 : 0x4208);
        g.setTextColor(TCOL_WHITE, hasSDCard ? 0x03E0 : 0x4208);
        g.setCursor(379, 12);
        g.print("PNG");
    } else {
        g.fillRect(374, 8, 28, 18, 0x4208);
        g.setTextColor(0xFD20, 0x4208);
        g.setCursor(379, 12);
        g.print("PRC");
    }

    // Power Shortage Warning Badge (blinks when grid exceeds plant capacity)
    if (s.powerShortage) {
        uint16_t pwrBg = unpoweredBlinkOn ? 0xF800 : 0x6000;
        uint16_t pwrFg = unpoweredBlinkOn ? 0xFFE0 : TCOL_WHITE;
        g.fillRect(406, 8, 32, 18, pwrBg);
        g.drawRect(406, 8, 32, 18, 0xFFE0);
        g.setTextColor(pwrFg, pwrBg);
        g.setCursor(410, 12);
        g.print("PWR!");
    }

    // Touch Action Buttons on HUD
    auto drawBtn = [&](int x, int y, int w, int h, const char* txt, uint16_t bg, uint16_t fg) {
        g.fillRect(x, y, w, h, bg);
        g.drawRect(x, y, w, h, 0x8410);
        g.setTextColor(fg, bg);
        g.setCursor(x + 6, y + 9);
        g.print(txt);
    };

    char taxBuf[12];
    snprintf(taxBuf, sizeof(taxBuf), "TAX:%d%%", (int)s.cityTax);
    drawBtn(442, 5, 56, 26, taxBuf, 0x2965, TCOL_WHITE);
    drawBtn(502, 5, 52, 26, showMinimap ? "MAP:ON" : "MAP", showMinimap ? 0x03E0 : 0x2965, TCOL_WHITE);
    drawBtn(558, 5, 56, 26, currentSpeed == SPEED_PAUSE ? "PAUSE" : (currentSpeed == SPEED_FAST ? "FAST>>" : "NORM>"), 0x2965, TCOL_WHITE);
    drawBtn(618, 5, 54, 26, "SAVE", 0x2965, 0x5FE0);
    drawBtn(676, 5, 56, 26, "LOAD", 0x2965, 0xFFE0);

    bool undoReady = engine.canUndo();
    drawBtn(736, 5, 58, 26, "UNDO", undoReady ? 0x2965 : 0x18C3, undoReady ? 0xFD20 : 0x6B4D);

    if (present) {
        presentRect(0, 0, SCREEN_W, HUD_H);
    }
}

// Left Toolbar
void renderToolbar(bool present) {
    LovyanGFX& g = canvas();
    g.fillRect(0, HUD_H, TOOLBAR_W, VIEW_H, 0x10A2);
    g.drawFastVLine(TOOLBAR_W - 1, HUD_H, VIEW_H, 0x52AA);
    g.setTextSize(1);

    for (int i = 0; i < NUM_TOOLS; i++) {
        int by = HUD_H + (i * TOOL_BTN_H) + 2;
        bool isSel = (i == selectedToolIdx);

        uint16_t bg = isSel ? 0x2B85 : 0x18C3;
        uint16_t border = isSel ? 0xFFE0 : 0x4208;

        g.fillRect(2, by, TOOLBAR_W - 4, TOOL_BTN_H - 2, bg);
        g.drawRect(2, by, TOOLBAR_W - 4, TOOL_BTN_H - 2, border);

        // Color swatch indicator bar (matching P4 edition)
        g.fillRect(5, by + 3, 5, TOOL_BTN_H - 8, TOOLS[i].iconColor);

        // Tool Name (crisp ASCII)
        g.setTextColor(TCOL_WHITE, bg);
        g.setCursor(14, by + 4);
        g.print(TOOLS[i].label);

        // Tool Cost
        g.setTextColor(isSel ? 0xFFE0 : 0x9CD3, bg);
        g.setCursor(14, by + 14);
        g.print(TOOLS[i].cost);
    }

    if (present) {
        presentRect(0, HUD_H, TOOLBAR_W, VIEW_H);
    }
}

// Main Viewport (676 x 444 px, 42 x 27 tiles of 16x16)
// Renders into offscreen screenSprite + composites minimap & advisor toast -> single atomic push
void renderViewport(bool present) {
    if (screenSpriteReady) {
        // 1. Fast PSRAM-to-PSRAM 16x16 tile copies
        for (int vy = 0; vy < VIEW_TILES_Y; vy++) {
            int wy = camY + vy;
            int py = VIEW_Y + (vy * TILE_SZ);
            for (int vx = 0; vx < VIEW_TILES_X; vx++) {
                int wx = camX + vx;
                int px = VIEW_X + (vx * TILE_SZ);
                tileMgr.drawTileFast(screenSprite, px, py, engine.getTileRaw(wx, wy), unpoweredBlinkOn);
            }
        }

        // Clear narrow 4px right / 12px bottom margins (so closing minimap leaves no sliver)
        screenSprite.fillRect(VIEW_X + VIEW_TILES_X * TILE_SZ, VIEW_Y,
                              VIEW_W - VIEW_TILES_X * TILE_SZ, VIEW_H, TCOL_BLACK);
        screenSprite.fillRect(VIEW_X, VIEW_Y + VIEW_TILES_Y * TILE_SZ,
                              VIEW_W, VIEW_H - VIEW_TILES_Y * TILE_SZ, TCOL_BLACK);

        // 2. Overlay dynamic sprites onto offscreen screenSprite
        spriteMgr.drawAllSprites(screenSprite, engine.getSprites(), engine.getMaxSprites(),
                                 camX, camY, VIEW_X, VIEW_Y,
                                 VIEW_TILES_X * TILE_SZ, VIEW_TILES_Y * TILE_SZ);

        // 3. Optional brief advisor message toast at bottom-left of viewport (5s)
        if (lastAdvisorMsg[0] != '\0' && (millis() - lastAdvisorMs < 5000)) {
            int toastW = 300;
            int toastY = SCREEN_H - 16;
            screenSprite.fillRect(VIEW_X + 2, toastY, toastW, 14, 0x1082);
            screenSprite.drawRect(VIEW_X + 2, toastY, toastW, 14, 0xFFE0);
            screenSprite.setTextSize(1);
            screenSprite.setTextColor(0xFFE0, 0x1082);
            screenSprite.setCursor(VIEW_X + 6, toastY + 3);
            char clipped[48];
            snprintf(clipped, sizeof(clipped), "%.46s", lastAdvisorMsg);
            screenSprite.print(clipped);
        }

        // 4. Composite minimap into screenSprite BEFORE presenting (zero flicker!)
        if (showMinimap) {
            renderMinimap(false, false);
        }

        if (present) {
            presentRect(VIEW_X, VIEW_Y, VIEW_W, VIEW_H);
        }
    } else {
        lcd.startWrite();
        for (int vy = 0; vy < VIEW_TILES_Y; vy++) {
            for (int vx = 0; vx < VIEW_TILES_X; vx++) {
                int wx = camX + vx;
                int wy = camY + vy;
                int px = VIEW_X + (vx * TILE_SZ);
                int py = VIEW_Y + (vy * TILE_SZ);
                tileMgr.drawTile(lcd, px, py, engine.getTileRaw(wx, wy), unpoweredBlinkOn);
            }
        }
        spriteMgr.drawAllSprites(lcd, engine.getSprites(), engine.getMaxSprites(),
                                 camX, camY, VIEW_X, VIEW_Y,
                                 VIEW_TILES_X * TILE_SZ, VIEW_TILES_Y * TILE_SZ);
        lcd.endWrite();
        if (showMinimap) renderMinimap(false, true);
    }
}

// Allocate offscreen minimap sprites once in Octal PSRAM (~216 KB total)
static bool ensureMinimapSprites() {
    if (minimapSpritesReady) return true;

    minimapBaseSprite.setPsram(true);
    minimapBaseSprite.setColorDepth(16);
    if (!minimapBaseSprite.createSprite(MINIMAP_W, MINIMAP_H)) {
        return false;
    }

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

// Rebuild static/overlay minimap base layer into offscreen PSRAM sprite
static void rebuildMinimapBase() {
    // Window Frame & Header
    minimapBaseSprite.fillScreen(0x0841);
    minimapBaseSprite.drawRect(0, 0, MINIMAP_W, MINIMAP_H, TCOL_WHITE);
    minimapBaseSprite.fillRect(1, 1, MINIMAP_W - 2, MINIMAP_HDR_H, 0x2965);
    minimapBaseSprite.setTextSize(1);
    minimapBaseSprite.setTextColor(TCOL_WHITE, 0x2965);
    minimapBaseSprite.setCursor(6, 5);
    const char* mapTitle = "RADAR";
    if (minimapMode == MINIMAP_TRAFFIC)        mapTitle = "TRAFFIC";
    else if (minimapMode == MINIMAP_POWER)     mapTitle = "POWER";
    else if (minimapMode == MINIMAP_POLLUTION) mapTitle = "POLLUTE";
    else if (minimapMode == MINIMAP_CRIME)     mapTitle = "CRIME";
    else if (minimapMode == MINIMAP_FIRE)      mapTitle = "FIRE";
    minimapBaseSprite.print(mapTitle);

    // Fire coverage overlay toggle button [FIR]
    uint16_t firBg = (minimapMode == MINIMAP_FIRE) ? 0xD800 : 0x4208;
    minimapBaseSprite.fillRect(MINIMAP_W - 169, 2, 28, 14, firBg);
    minimapBaseSprite.drawRect(MINIMAP_W - 169, 2, 28, 14, TCOL_WHITE);
    minimapBaseSprite.setTextColor(TCOL_WHITE, firBg);
    minimapBaseSprite.setCursor(MINIMAP_W - 164, 5);
    minimapBaseSprite.print("FIR");

    // Crime overlay toggle button [CRM]
    uint16_t crmBg = (minimapMode == MINIMAP_CRIME) ? 0xB800 : 0x4208;
    minimapBaseSprite.fillRect(MINIMAP_W - 139, 2, 28, 14, crmBg);
    minimapBaseSprite.drawRect(MINIMAP_W - 139, 2, 28, 14, TCOL_WHITE);
    minimapBaseSprite.setTextColor(TCOL_WHITE, crmBg);
    minimapBaseSprite.setCursor(MINIMAP_W - 134, 5);
    minimapBaseSprite.print("CRM");

    // Pollution overlay toggle button [POL]
    uint16_t polBg = (minimapMode == MINIMAP_POLLUTION) ? 0xA814 : 0x4208;
    minimapBaseSprite.fillRect(MINIMAP_W - 109, 2, 28, 14, polBg);
    minimapBaseSprite.drawRect(MINIMAP_W - 109, 2, 28, 14, TCOL_WHITE);
    minimapBaseSprite.setTextColor(TCOL_WHITE, polBg);
    minimapBaseSprite.setCursor(MINIMAP_W - 104, 5);
    minimapBaseSprite.print("POL");

    // Traffic overlay toggle button [TRF]
    uint16_t trfBg = (minimapMode == MINIMAP_TRAFFIC) ? 0xD320 : 0x4208;
    minimapBaseSprite.fillRect(MINIMAP_W - 79, 2, 28, 14, trfBg);
    minimapBaseSprite.drawRect(MINIMAP_W - 79, 2, 28, 14, TCOL_WHITE);
    minimapBaseSprite.setTextColor(TCOL_WHITE, trfBg);
    minimapBaseSprite.setCursor(MINIMAP_W - 74, 5);
    minimapBaseSprite.print("TRF");

    // Power grid overlay toggle button [PWR]
    uint16_t pwrBg = (minimapMode == MINIMAP_POWER) ? 0xC500 : 0x4208;
    minimapBaseSprite.fillRect(MINIMAP_W - 49, 2, 28, 14, pwrBg);
    minimapBaseSprite.drawRect(MINIMAP_W - 49, 2, 28, 14, TCOL_WHITE);
    minimapBaseSprite.setTextColor(TCOL_WHITE, pwrBg);
    minimapBaseSprite.setCursor(MINIMAP_W - 44, 5);
    minimapBaseSprite.print("PWR");

    // Close button [X]
    minimapBaseSprite.fillRect(MINIMAP_W - 18, 2, 14, 14, 0xE945);
    minimapBaseSprite.drawLine(MINIMAP_W - 15, 5, MINIMAP_W - 8, 12, TCOL_WHITE);
    minimapBaseSprite.drawLine(MINIMAP_W - 8, 5, MINIMAP_W - 15, 12, TCOL_WHITE);

    // Render 120 x 100 world tiles into 240 x 200 pixels via row scanlines (200 pushes vs 12,000 fillRects)
    static uint16_t rowBuf[WORLD_X * 2];
    for (int y = 0; y < WORLD_Y; y++) {
        for (int x = 0; x < WORLD_X; x++) {
            uint16_t raw = engine.getTileRaw(x, y);
            uint16_t tid = raw & TILE_MASK;
            uint16_t col = TCOL_DIRT;

            if (minimapMode == MINIMAP_TRAFFIC) {
                uint8_t trf = engine.getTrafficDensity(x, y);
                if (trf >= 192)      col = 0xF800;      // Gridlock Red
                else if (trf >= 128) col = 0xFD20;      // Heavy Orange
                else if (trf >= 64)  col = 0xFFE0;      // Moderate Yellow
                else if (trf > 0)    col = 0x07E0;      // Light Green
                else if (isWater(tid)) col = 0x08B2;    // Dim Water
                else if (isRoad(tid) || isRail(tid)) col = 0x4208; // Empty Road/Rail
                else                 col = 0x10A2;      // Dim Land
            } else if (minimapMode == MINIMAP_POLLUTION) {
                uint8_t pol = engine.getPollutionDensity(x, y);
                if (pol >= 160)      col = 0xF810;      // Severe Toxic Magenta-Red
                else if (pol >= 110) col = 0xF800;      // Heavy Pollution Red
                else if (pol >= 60)  col = 0xFD20;      // High Pollution Orange
                else if (pol >= 25)  col = 0xFFE0;      // Moderate Pollution Yellow
                else if (pol >= 8)   col = 0x87E0;      // Light Trace Green-Yellow
                else if (isWater(tid)) col = 0x08B2;    // Dim Water
                else if (isRoad(tid) || isRail(tid)) col = 0x4208; // Dim Road/Rail
                else                 col = 0x10A2;      // Clean Land
            } else if (minimapMode == MINIMAP_CRIME) {
                if (tid >= POLICESTBASE && tid < POLICESTBASE + 9) {
                    col = 0x05FF;                       // Police Station Cyan-Blue
                } else {
                    uint8_t crm = engine.getCrimeDensity(x, y);
                    if (crm >= 180)      col = 0xF810;  // Severe Crime Magenta-Red
                    else if (crm >= 130) col = 0xF800;  // High Crime Red
                    else if (crm >= 80)  col = 0xFD20;  // Elevated Crime Orange
                    else if (crm >= 40)  col = 0xFFE0;  // Moderate Crime Yellow
                    else if (crm >= 10)  col = 0x87E0;  // Low Crime Green-Yellow
                    else if (isWater(tid)) col = 0x08B2;// Dim Water
                    else if (engine.getPoliceCoverage(x, y) >= 40) col = 0x0190; // Policed Safe Zone Tint
                    else if (isRoad(tid) || isRail(tid)) col = 0x4208;           // Dim Road/Rail
                    else                 col = 0x10A2;  // Clean Land
                }
            } else if (minimapMode == MINIMAP_FIRE) {
                if (tid >= FIREBASE && tid <= LASTFIRE) {
                    col = unpoweredBlinkOn ? 0xFFE0 : 0xF800; // Blinking Active Fire Alert
                } else if (tid >= FIRESTBASE && tid < FIRESTBASE + 9) {
                    col = 0xF800;                             // Fire Station Bright Red
                } else if (isWater(tid)) {
                    col = 0x08B2;                             // Dim Water
                } else {
                    uint8_t cov = engine.getFireCoverage(x, y);
                    if (cov > 100)       col = 0x07E0;        // Full Coverage (Rate=1) Green
                    else if (cov > 20)   col = 0x05B0;        // Strong Coverage (Rate=2) Teal
                    else if (cov > 0)    col = 0x02F4;        // Edge Coverage (Rate=3) Blue-Teal
                    else if ((raw & BURNBIT) && tid >= ROADBASE) col = 0x38A0; // Unprotected Building
                    else if (isRoad(tid) || isRail(tid)) col = 0x4208;         // Dim Road/Rail
                    else                 col = 0x10A2;        // Unprotected Open Land
                }
            } else if (minimapMode == MINIMAP_POWER) {
                bool isPwr = (raw & PWRBIT) != 0;
                bool isZ = (raw & ZONEBIT) != 0;
                bool isZoneTile = isResidential(raw) || isCommercial(raw) || isIndustrial(raw) ||
                                  isIndSmoke(raw) || isSpecialZone(raw) ||
                                  (tid >= COALSMOKE1 && tid <= LASTCOALSMOKE) ||
                                  (tid >= NUKESWIRL1 && tid <= LASTNUKESWIRL) ||
                                  (tid >= RADAR0 && tid <= LASTRADAR) ||
                                  (tid >= FOOTBALLGAME1 && tid <= LASTFOOTBALL);
                if (isZ && !isPwr) {
                    // Blinking unpowered zone center (high-contrast alert)
                    col = unpoweredBlinkOn ? 0xFFE0 : 0x05FF;
                } else if (isZoneTile) {
                    if (isPwr) {
                        bool isPlant = (tid >= COALBASE && tid <= LASTPOWERPLANT) ||
                                       (tid >= NUCLEARBASE && tid <= LASTZONE);
                        col = isPlant ? 0xF800 : 0xFA20; // Powered plant / zone (Red-Orange)
                    } else {
                        col = 0x05FF;                    // Unpowered zone (Electric Cyan-Blue)
                    }
                } else if (isWire(raw)) {
                    col = isPwr ? 0xFFE0 : 0x035F;       // Powered wire Yellow / Unpowered Blue
                } else if (isWater(tid)) {
                    col = 0x08B2;                        // Dim Water
                } else if (isRoad(tid) || isRail(tid)) {
                    col = 0x4208;                        // Dim Road/Rail
                } else {
                    col = 0x10A2;                        // Dim Land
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

            rowBuf[x * 2]     = col;
            rowBuf[x * 2 + 1] = col;
        }
        int py = MINIMAP_MAP_OY + (y * 2);
        minimapBaseSprite.pushImage(MINIMAP_MAP_OX, py,     WORLD_X * 2, 1, (const lgfx::rgb565_t*)rowBuf);
        minimapBaseSprite.pushImage(MINIMAP_MAP_OX, py + 1, WORLD_X * 2, 1, (const lgfx::rgb565_t*)rowBuf);
    }

    minimapBaseDirty = false;
}

// Floating Full Minimap Window (Offscreen double-buffered -> composited into screenSprite)
void renderMinimap(bool forceRebuildBase, bool present) {
    if (!showMinimap) return;
    if (!ensureMinimapSprites()) return;

    if (forceRebuildBase || minimapBaseDirty) {
        rebuildMinimapBase();
    }

    // Fast copy of cached base terrain + frame into compositing sprite
    memcpy(minimapSprite.getBuffer(),
           minimapBaseSprite.getBuffer(),
           (size_t)MINIMAP_W * (size_t)MINIMAP_H * sizeof(uint16_t));

    // Overlay active sprite blips clamped inside map canvas
    const SimSprite* spList = engine.getSprites();
    for (int i = 0; i < engine.getMaxSprites(); i++) {
        if (spList[i].frame == 0) continue;
        int sx = (spList[i].x + spList[i].xHot) >> 4;
        int sy = (spList[i].y + spList[i].yHot) >> 4;
        if (sx < 0 || sx >= WORLD_X || sy < 0 || sy >= WORLD_Y) continue;

        bool isDisaster = (spList[i].type == SPRITE_MONSTER ||
                           spList[i].type == SPRITE_TORNADO ||
                           spList[i].type == SPRITE_EXPLOSION);
        uint16_t blipCol = isDisaster ? 0xF81F : TCOL_WHITE;
        int blipSz = isDisaster ? 4 : 3;
        int bx = constrain(MINIMAP_MAP_OX + (sx * 2) - 1, MINIMAP_MAP_OX, MINIMAP_MAP_OX + WORLD_X * 2 - blipSz);
        int by = constrain(MINIMAP_MAP_OY + (sy * 2) - 1, MINIMAP_MAP_OY, MINIMAP_MAP_OY + WORLD_Y * 2 - blipSz);
        minimapSprite.fillRect(bx, by, blipSz, blipSz, blipCol);
    }

    // Overlay viewport outline box
    int boxX = MINIMAP_MAP_OX + (camX * 2);
    int boxY = MINIMAP_MAP_OY + (camY * 2);
    minimapSprite.drawRect(boxX, boxY, VIEW_TILES_X * 2, VIEW_TILES_Y * 2, TCOL_WHITE);

    // Composite into offscreen screenSprite for zero-flicker display
    if (screenSpriteReady) {
        minimapSprite.pushSprite(&screenSprite, MINIMAP_X, MINIMAP_Y);
        if (present) {
            presentRect(MINIMAP_X, MINIMAP_Y, MINIMAP_W, MINIMAP_H);
        }
    } else {
        minimapSprite.pushSprite(MINIMAP_X, MINIMAP_Y);
    }
}

// Modal LOAD City File-Selection Dialog
void renderLoadDialog() {
    if (!showLoadDialog) return;
    LovyanGFX& g = canvas();

    int totalPages = (loadFileCount + LOAD_ROWS_PER_PAGE - 1) / LOAD_ROWS_PER_PAGE;
    if (totalPages < 1) totalPages = 1;
    if (loadPage >= totalPages) loadPage = totalPages - 1;
    if (loadPage < 0) loadPage = 0;

    // Dialog shadow & frame
    g.fillRect(LOAD_DLG_X + 4, LOAD_DLG_Y + 4, LOAD_DLG_W, LOAD_DLG_H, 0x0000);
    g.fillRect(LOAD_DLG_X, LOAD_DLG_Y, LOAD_DLG_W, LOAD_DLG_H, 0x0841);
    g.drawRect(LOAD_DLG_X, LOAD_DLG_Y, LOAD_DLG_W, LOAD_DLG_H, TCOL_WHITE);
    g.drawRect(LOAD_DLG_X + 1, LOAD_DLG_Y + 1, LOAD_DLG_W - 2, LOAD_DLG_H - 2, 0x52AA);

    // Title Bar
    g.fillRect(LOAD_DLG_X + 2, LOAD_DLG_Y + 2, LOAD_DLG_W - 4, LOAD_HDR_H - 2, 0x2965);
    g.setTextSize(1);
    g.setTextColor(TCOL_WHITE, 0x2965);
    g.setCursor(LOAD_DLG_X + 10, LOAD_DLG_Y + 10);
    g.printf("LOAD CITY (.cty) - %s (%d)", hasSDCard ? "SD" : "LittleFS", loadFileCount);

    // Close [X] button
    int closeX = LOAD_DLG_X + LOAD_DLG_W - 28;
    int closeY = LOAD_DLG_Y + 4;
    g.fillRect(closeX, closeY, 22, 20, 0xE945);
    g.drawRect(closeX, closeY, 22, 20, TCOL_WHITE);
    g.setTextColor(TCOL_WHITE, 0xE945);
    g.setCursor(closeX + 8, closeY + 6);
    g.print("X");

    // File List Area
    if (loadFileCount == 0) {
        g.setTextColor(0xFD20, 0x0841);
        g.setCursor(LOAD_DLG_X + 95, LOAD_LIST_Y + 95);
        g.print("No .cty files found in / or /cities");
        g.setTextColor(0x9CD3, 0x0841);
        g.setCursor(LOAD_DLG_X + 115, LOAD_LIST_Y + 118);
        g.print("Press SAVE first to create /city.cty");
    } else {
        int startIdx = loadPage * LOAD_ROWS_PER_PAGE;
        for (int r = 0; r < LOAD_ROWS_PER_PAGE; r++) {
            int idx = startIdx + r;
            if (idx >= loadFileCount) break;

            int ry = LOAD_LIST_Y + (r * LOAD_ROW_H);
            bool isSel = (idx == loadSelectedIdx);
            uint16_t rowBg = isSel ? 0x2B85 : ((r & 1) ? 0x18C3 : 0x10A2);
            uint16_t rowBorder = isSel ? 0xFFE0 : 0x3186;

            g.fillRect(LOAD_DLG_X + 8, ry, LOAD_DLG_W - 16, LOAD_ROW_H - 2, rowBg);
            g.drawRect(LOAD_DLG_X + 8, ry, LOAD_DLG_W - 16, LOAD_ROW_H - 2, rowBorder);

            g.setTextColor(isSel ? 0xFFE0 : TCOL_WHITE, rowBg);
            g.setCursor(LOAD_DLG_X + 16, ry + 10);
            g.print(loadFiles[idx].label);

            const char* badge = "INVALID";
            uint16_t badgeCol = 0xF800;
            if (loadFiles[idx].size == CTY_FILE_SIZE) {
                badge = "27,120 B";
                badgeCol = 0x5FE0;
            } else if (loadFiles[idx].size == CTY_FILE_SIZE + CTY_MACBINARY_HEADER_SIZE) {
                badge = "Mac .cty";
                badgeCol = 0x4DDF;
            }
            g.setTextColor(badgeCol, rowBg);
            g.setCursor(LOAD_DLG_X + LOAD_DLG_W - 76, ry + 10);
            g.print(badge);
        }
    }

    // Footer separator
    g.drawFastHLine(LOAD_DLG_X + 8, LOAD_FOOTER_Y - 8, LOAD_DLG_W - 16, 0x52AA);

    auto drawDlgBtn = [&](int x, int y, int w, int h, const char* txt, uint16_t bg, uint16_t fg, uint16_t border) {
        g.fillRect(x, y, w, h, bg);
        g.drawRect(x, y, w, h, border);
        g.setTextColor(fg, bg);
        int txtW = (int)strlen(txt) * 6;
        g.setCursor(x + (w - txtW) / 2, y + (h - 8) / 2);
        g.print(txt);
    };

    bool canPrev = (loadPage > 0);
    bool canNext = (loadPage + 1 < totalPages);
    drawDlgBtn(LOAD_DLG_X + 8, LOAD_FOOTER_Y, 68, 30, "< PREV",
               canPrev ? 0x2965 : 0x18C3, canPrev ? TCOL_WHITE : 0x6B4D, canPrev ? 0x8410 : 0x3186);

    g.setTextColor(TCOL_WHITE, 0x0841);
    g.setCursor(LOAD_DLG_X + 84, LOAD_FOOTER_Y + 11);
    g.printf("%d/%d", loadPage + 1, totalPages);

    drawDlgBtn(LOAD_DLG_X + 116, LOAD_FOOTER_Y, 68, 30, "NEXT >",
               canNext ? 0x2965 : 0x18C3, canNext ? TCOL_WHITE : 0x6B4D, canNext ? 0x8410 : 0x3186);

    drawDlgBtn(LOAD_DLG_X + 296, LOAD_FOOTER_Y, 80, 30, "CANCEL", 0x4208, TCOL_WHITE, 0x8410);

    bool canLoad = (loadSelectedIdx >= 0 && loadSelectedIdx < loadFileCount && loadFiles[loadSelectedIdx].validSize);
    drawDlgBtn(LOAD_DLG_X + 384, LOAD_FOOTER_Y, 88, 30, "LOAD",
               canLoad ? 0x03E0 : 0x18C3, canLoad ? TCOL_WHITE : 0x6B4D, canLoad ? TCOL_WHITE : 0x3186);

    presentRect(LOAD_DLG_X, LOAD_DLG_Y, LOAD_DLG_W + 4, LOAD_DLG_H + 4);
}

void openLoadDialog() {
    scanCityFiles();
    showLoadDialog = true;
    renderLoadDialog();
}

void closeLoadDialog() {
    showLoadDialog = false;
    renderHUD(false);
    renderToolbar(false);
    renderViewport(false);
    presentRect(0, 0, SCREEN_W, SCREEN_H);
}

void handleLoadDialogTouch(uint16_t tx, uint16_t ty) {
    // Tap outside dialog closes it
    if (tx < LOAD_DLG_X || tx > LOAD_DLG_X + LOAD_DLG_W ||
        ty < LOAD_DLG_Y || ty > LOAD_DLG_Y + LOAD_DLG_H) {
        closeLoadDialog();
        return;
    }

    // Close [X] button in header
    if (tx >= LOAD_DLG_X + LOAD_DLG_W - 32 && ty <= LOAD_DLG_Y + LOAD_HDR_H) {
        closeLoadDialog();
        return;
    }

    // File list row selection
    if (ty >= LOAD_LIST_Y && ty < LOAD_LIST_Y + (LOAD_ROWS_PER_PAGE * LOAD_ROW_H)) {
        int row = (ty - LOAD_LIST_Y) / LOAD_ROW_H;
        int idx = (loadPage * LOAD_ROWS_PER_PAGE) + row;
        if (idx >= 0 && idx < loadFileCount) {
            loadSelectedIdx = idx;
            renderLoadDialog();
        }
        return;
    }

    // Footer buttons
    if (ty >= LOAD_FOOTER_Y && ty <= LOAD_FOOTER_Y + 30) {
        int totalPages = (loadFileCount + LOAD_ROWS_PER_PAGE - 1) / LOAD_ROWS_PER_PAGE;
        if (totalPages < 1) totalPages = 1;

        // [< PREV]
        if (tx >= LOAD_DLG_X + 8 && tx <= LOAD_DLG_X + 76) {
            if (loadPage > 0) {
                loadPage--;
                loadSelectedIdx = loadPage * LOAD_ROWS_PER_PAGE;
                renderLoadDialog();
            }
            return;
        }
        // [NEXT >]
        if (tx >= LOAD_DLG_X + 116 && tx <= LOAD_DLG_X + 184) {
            if (loadPage + 1 < totalPages) {
                loadPage++;
                loadSelectedIdx = loadPage * LOAD_ROWS_PER_PAGE;
                renderLoadDialog();
            }
            return;
        }
        // [CANCEL]
        if (tx >= LOAD_DLG_X + 296 && tx <= LOAD_DLG_X + 376) {
            closeLoadDialog();
            return;
        }
        // [LOAD]
        if (tx >= LOAD_DLG_X + 384 && tx <= LOAD_DLG_X + 472) {
            if (loadSelectedIdx >= 0 && loadSelectedIdx < loadFileCount && loadFiles[loadSelectedIdx].validSize) {
                const char* targetPath = loadFiles[loadSelectedIdx].path;
                bool ok = engine.loadCity(getActiveFS(), targetPath);
                if (ok) {
                    int16_t loadedSpeed = engine.getSimSpeed();
                    if (loadedSpeed <= 0) currentSpeed = SPEED_PAUSE;
                    else if (loadedSpeed >= 3) currentSpeed = SPEED_FAST;
                    else currentSpeed = SPEED_NORMAL;
                    Serial.printf("[Storage] Loaded city: %s\n", targetPath);
                } else {
                    Serial.printf("[Storage] Failed to load city: %s\n", targetPath);
                }
                showLoadDialog = false;
                minimapBaseDirty = true;
                lastBuiltTileX = -1;
                lastBuiltTileY = -1;
                renderHUD(false);
                renderToolbar(false);
                renderViewport(false);
                presentRect(0, 0, SCREEN_W, SCREEN_H);

                LovyanGFX& g = canvas();
                g.fillRect(676, 5, 56, 26, ok ? 0x03E0 : 0xE945);
                g.setTextSize(1);
                g.setTextColor(TCOL_WHITE, ok ? 0x03E0 : 0xE945);
                g.setCursor(682, 14);
                g.print(ok ? "LOADED" : "ERR");
                presentRect(676, 5, 56, 26);
                delay(200);
                renderHUD();
            }
            return;
        }
    }
}

// Modal CITY BUDGET Dialog (Canonical Micropolis tax & road/fire/police funding)
void renderBudgetDialog() {
    if (!showBudgetDialog) return;
    LovyanGFX& g = canvas();
    engine.previewBudget();

    const CityStats& s = engine.getStats();
    BudgetSummary b = engine.getBudgetSummary();

    // Shadow & frame
    g.fillRect(BDG_DLG_X + 4, BDG_DLG_Y + 4, BDG_DLG_W, BDG_DLG_H, 0x0000);
    g.fillRect(BDG_DLG_X, BDG_DLG_Y, BDG_DLG_W, BDG_DLG_H, 0x0841);
    g.drawRect(BDG_DLG_X, BDG_DLG_Y, BDG_DLG_W, BDG_DLG_H, TCOL_WHITE);
    g.drawRect(BDG_DLG_X + 1, BDG_DLG_Y + 1, BDG_DLG_W - 2, BDG_DLG_H - 2, 0x52AA);

    // Header bar
    g.fillRect(BDG_DLG_X + 2, BDG_DLG_Y + 2, BDG_DLG_W - 4, BDG_HDR_H - 2, 0x2965);
    g.setTextSize(1);
    g.setTextColor(TCOL_WHITE, 0x2965);
    g.setCursor(BDG_DLG_X + 10, BDG_DLG_Y + 10);
    g.printf("%s - %u", b.budgetPending ? "ANNUAL BUDGET REVIEW" : "CITY BUDGET", (unsigned)s.year);

    // Close [X] button
    int closeX = BDG_DLG_X + BDG_DLG_W - 28;
    int closeY = BDG_DLG_Y + 4;
    g.fillRect(closeX, closeY, 22, 20, 0xE945);
    g.drawRect(closeX, closeY, 22, 20, TCOL_WHITE);
    g.setTextColor(TCOL_WHITE, 0xE945);
    g.setCursor(closeX + 8, closeY + 6);
    g.print("X");

    auto drawBtn = [&](int x, int y, int w, int h, const char* txt, uint16_t bg, uint16_t fg, uint16_t border) {
        g.fillRect(x, y, w, h, bg);
        g.drawRect(x, y, w, h, border);
        g.setTextColor(fg, bg);
        int txtW = (int)strlen(txt) * 6;
        g.setCursor(x + (w - txtW) / 2, y + (h - 8) / 2);
        g.print(txt);
    };

    // Tax Rate Row (0..20%)
    g.fillRect(BDG_DLG_X + 10, BDG_TAX_Y, BDG_DLG_W - 20, 30, 0x18C3);
    g.drawRect(BDG_DLG_X + 10, BDG_TAX_Y, BDG_DLG_W - 20, 30, 0x4208);
    g.setTextColor(0xFFE0, 0x18C3);
    g.setCursor(BDG_DLG_X + 20, BDG_TAX_Y + 11);
    g.print("TAX RATE");

    drawBtn(BDG_DLG_X + 130, BDG_TAX_Y + 3, 34, 24, "-", 0x2965, TCOL_WHITE, 0x8410);
    g.setTextColor(TCOL_WHITE, 0x18C3);
    g.setCursor(BDG_DLG_X + 174, BDG_TAX_Y + 11);
    g.printf("%2d%%", (int)s.cityTax);
    drawBtn(BDG_DLG_X + 206, BDG_TAX_Y + 3, 34, 24, "+", 0x2965, TCOL_WHITE, 0x8410);

    g.setTextColor(0x5FE0, 0x18C3);
    g.setCursor(BDG_DLG_X + 260, BDG_TAX_Y + 11);
    g.printf("Est. Tax: +$%ld", (long)b.taxFund);

    // Department Funding Rows (Road & Rail, Fire Dept, Police Dept)
    auto drawFundRow = [&](int ry, const char* label, int16_t pct, int32_t spend, int32_t req, uint16_t barCol) {
        g.fillRect(BDG_DLG_X + 10, ry, BDG_DLG_W - 20, 32, 0x10A2);
        g.drawRect(BDG_DLG_X + 10, ry, BDG_DLG_W - 20, 32, 0x3186);

        g.setTextColor(TCOL_WHITE, 0x10A2);
        g.setCursor(BDG_DLG_X + 18, ry + 12);
        g.print(label);

        drawBtn(BDG_DLG_X + 130, ry + 4, 34, 24, "-10", 0x2965, TCOL_WHITE, 0x8410);
        g.setTextColor(0xFFE0, 0x10A2);
        g.setCursor(BDG_DLG_X + 170, ry + 12);
        g.printf("%3d%%", (int)pct);
        drawBtn(BDG_DLG_X + 206, ry + 4, 34, 24, "+10", 0x2965, TCOL_WHITE, 0x8410);

        int barX = BDG_DLG_X + 250;
        int barY = ry + 10;
        int barW = 84;
        g.fillRect(barX, barY, barW, 12, 0x18C3);
        g.drawRect(barX, barY, barW, 12, 0x52AA);
        int fillW = ((int)pct * (barW - 2)) / 100;
        if (fillW > 0) {
            g.fillRect(barX + 1, barY + 1, fillW, 10, barCol);
        }

        g.setTextColor(0xDF1B, 0x10A2);
        g.setCursor(BDG_DLG_X + 342, ry + 12);
        g.printf("$%ld / $%ld", (long)spend, (long)req);
    };

    drawFundRow(BDG_ROW0_Y, "ROADS & RAIL", s.roadPercent,   b.roadSpend,   b.roadFund,   0xFCA0);
    drawFundRow(BDG_ROW1_Y, "FIRE DEPT",    s.firePercent,   b.fireSpend,   b.fireFund,   0xF800);
    drawFundRow(BDG_ROW2_Y, "POLICE DEPT",  s.policePercent, b.policeSpend, b.policeFund, 0x4DDF);

    // Financial Summary Box
    int32_t totalSpend = b.roadSpend + b.fireSpend + b.policeSpend;
    int32_t projectedFunds = s.totalFunds + b.cashFlow;
    if (projectedFunds < 0) projectedFunds = 0;

    g.fillRect(BDG_DLG_X + 10, BDG_SUM_Y, BDG_DLG_W - 20, 100, 0x1082);
    g.drawRect(BDG_DLG_X + 10, BDG_SUM_Y, BDG_DLG_W - 20, 100, 0x52AA);

    g.setTextColor(0x5FE0, 0x1082);
    g.setCursor(BDG_DLG_X + 22, BDG_SUM_Y + 12);
    g.printf("Tax Revenue  : +$%ld", (long)b.taxFund);

    g.setTextColor(0xFD20, 0x1082);
    g.setCursor(BDG_DLG_X + 22, BDG_SUM_Y + 32);
    g.printf("Total Spend  : -$%ld", (long)totalSpend);

    uint16_t cfCol = (b.cashFlow >= 0) ? 0x5FE0 : 0xF800;
    g.setTextColor(cfCol, 0x1082);
    g.setCursor(BDG_DLG_X + 22, BDG_SUM_Y + 52);
    g.printf("Cash Flow    : %s$%ld", (b.cashFlow >= 0) ? "+" : "-", (long)(b.cashFlow >= 0 ? b.cashFlow : -b.cashFlow));

    g.setTextColor(TCOL_WHITE, 0x1082);
    g.setCursor(BDG_DLG_X + 22, BDG_SUM_Y + 76);
    g.printf("Funds: $%ld   ->   Next Year: $%ld", (long)s.totalFunds, (long)projectedFunds);

    g.setTextColor(0x9CD3, 0x1082);
    g.setCursor(BDG_DLG_X + 290, BDG_SUM_Y + 12);
    g.printf("Road Eff  : %d%%", (int)((b.roadEffect * 100) / 32));
    g.setCursor(BDG_DLG_X + 290, BDG_SUM_Y + 32);
    g.printf("Fire Eff  : %d%%", (int)(b.fireEffect / 10));
    g.setCursor(BDG_DLG_X + 290, BDG_SUM_Y + 52);
    g.printf("Police Eff: %d%%", (int)(b.policeEffect / 10));

    // Footer bar
    g.drawFastHLine(BDG_DLG_X + 10, BDG_FTR_Y - 8, BDG_DLG_W - 20, 0x52AA);

    drawBtn(BDG_DLG_X + 10, BDG_FTR_Y, 152, 30,
            b.autoBudget ? "AUTO BUDGET: ON" : "AUTO BUDGET: OFF",
            b.autoBudget ? 0x03E0 : 0x4208, TCOL_WHITE, 0x8410);

    drawBtn(BDG_DLG_X + BDG_DLG_W - 120, BDG_FTR_Y, 110, 30,
            b.budgetPending ? "ACCEPT & GO" : "OK / CLOSE",
            0x03E0, TCOL_WHITE, TCOL_WHITE);

    presentRect(BDG_DLG_X, BDG_DLG_Y, BDG_DLG_W + 4, BDG_DLG_H + 4);
}

void openBudgetDialog() {
    engine.previewBudget();
    showBudgetDialog = true;
    renderBudgetDialog();
}

void closeBudgetDialog() {
    if (engine.isBudgetPending()) {
        engine.commitPendingBudget();
    }
    showBudgetDialog = false;
    renderHUD(false);
    renderToolbar(false);
    renderViewport(false);
    presentRect(0, 0, SCREEN_W, SCREEN_H);
}

void handleBudgetDialogTouch(uint16_t tx, uint16_t ty) {
    // Tap outside dialog closes/commits it
    if (tx < BDG_DLG_X || tx > BDG_DLG_X + BDG_DLG_W ||
        ty < BDG_DLG_Y || ty > BDG_DLG_Y + BDG_DLG_H) {
        closeBudgetDialog();
        return;
    }

    // Close [X] button
    if (tx >= BDG_DLG_X + BDG_DLG_W - 32 && ty <= BDG_DLG_Y + BDG_HDR_H) {
        closeBudgetDialog();
        return;
    }

    const CityStats& s = engine.getStats();

    // Tax Rate [-] / [+]
    if (ty >= BDG_TAX_Y && ty <= BDG_TAX_Y + 30) {
        if (tx >= BDG_DLG_X + 130 && tx <= BDG_DLG_X + 164) {
            engine.setTaxRate(s.cityTax - 1);
            renderBudgetDialog();
            return;
        }
        if (tx >= BDG_DLG_X + 206 && tx <= BDG_DLG_X + 240) {
            engine.setTaxRate(s.cityTax + 1);
            renderBudgetDialog();
            return;
        }
    }

    // Department funding rows [-10] / [+10]
    int16_t rPct = s.roadPercent;
    int16_t pPct = s.policePercent;
    int16_t fPct = s.firePercent;
    bool budgetChanged = false;

    if (ty >= BDG_ROW0_Y && ty <= BDG_ROW0_Y + 32) {
        if (tx >= BDG_DLG_X + 130 && tx <= BDG_DLG_X + 164) { rPct -= 10; budgetChanged = true; }
        else if (tx >= BDG_DLG_X + 206 && tx <= BDG_DLG_X + 240) { rPct += 10; budgetChanged = true; }
    } else if (ty >= BDG_ROW1_Y && ty <= BDG_ROW1_Y + 32) {
        if (tx >= BDG_DLG_X + 130 && tx <= BDG_DLG_X + 164) { fPct -= 10; budgetChanged = true; }
        else if (tx >= BDG_DLG_X + 206 && tx <= BDG_DLG_X + 240) { fPct += 10; budgetChanged = true; }
    } else if (ty >= BDG_ROW2_Y && ty <= BDG_ROW2_Y + 32) {
        if (tx >= BDG_DLG_X + 130 && tx <= BDG_DLG_X + 164) { pPct -= 10; budgetChanged = true; }
        else if (tx >= BDG_DLG_X + 206 && tx <= BDG_DLG_X + 240) { pPct += 10; budgetChanged = true; }
    }

    if (budgetChanged) {
        engine.setBudget(rPct, pPct, fPct);
        renderBudgetDialog();
        return;
    }

    // Footer buttons
    if (ty >= BDG_FTR_Y && ty <= BDG_FTR_Y + 30) {
        // [AUTO BUDGET] toggle
        if (tx >= BDG_DLG_X + 10 && tx <= BDG_DLG_X + 162) {
            bool nextAuto = !engine.getAutoBudget();
            engine.setAutoBudget(nextAuto);
            if (!engine.isBudgetPending()) {
                renderBudgetDialog();
            } else {
                closeBudgetDialog();
            }
            return;
        }
        // [OK / ACCEPT]
        if (tx >= BDG_DLG_X + BDG_DLG_W - 120 && tx <= BDG_DLG_X + BDG_DLG_W - 10) {
            closeBudgetDialog();
            return;
        }
    }
}

// -----------------------------------------------------------------------------
// PNG Screenshot Capture to MicroSD (Method A: LovyanGFX createPng from screenSprite)
// -----------------------------------------------------------------------------
static void showScreenshotBadge(const char* txt, uint16_t bg, uint16_t fg) {
    LovyanGFX& g = canvas();
    g.fillRect(374, 8, 28, 18, bg);
    g.setTextSize(1);
    g.setTextColor(fg, bg);
    g.setCursor(379, 12);
    g.print(txt);
    presentRect(374, 8, 28, 18);
}

static bool saveScreenshotToSD() {
    if (!hasSDCard) {
        Serial.println("[Screenshot] MicroSD card is not mounted (SD-only).");
        showScreenshotBadge("NSD", 0xE945, TCOL_WHITE);
        delay(350);
        renderHUD();
        return false;
    }

    // Ensure /screenshots directory exists on SD
    if (!SD.exists("/screenshots")) {
        SD.mkdir("/screenshots");
    }

    // Find next unused sequential filename: /screenshots/shot_0001.png ..
    static uint16_t nextShotNum = 1;
    char path[48];
    bool foundSlot = false;
    while (nextShotNum <= 9999) {
        snprintf(path, sizeof(path), "/screenshots/shot_%04u.png", (unsigned)nextShotNum);
        if (!SD.exists(path)) {
            foundSlot = true;
            break;
        }
        nextShotNum++;
    }
    if (!foundSlot) {
        Serial.println("[Screenshot] No available filename slot (shot_0001..9999 full).");
        showScreenshotBadge("FUL", 0xE945, TCOL_WHITE);
        delay(350);
        renderHUD();
        return false;
    }

    // Capture full 800x480 clean backbuffer BEFORE drawing status feedback onto HUD
    uint32_t t0 = millis();
    size_t pngLen = 0;
    uint8_t* pngData = screenSpriteReady
        ? (uint8_t*)screenSprite.createPng(&pngLen, 0, 0, SCREEN_W, SCREEN_H)
        : (uint8_t*)lcd.createPng(&pngLen, 0, 0, lcd.width(), lcd.height());
    if (!pngData || pngLen == 0) {
        Serial.println("[Screenshot] createPng() failed (insufficient PSRAM/heap).");
        if (pngData) {
            free(pngData);
        }
        showScreenshotBadge("ERR", 0xE945, TCOL_WHITE);
        delay(350);
        renderHUD();
        return false;
    }

    showScreenshotBadge("SAV", 0x04DF, TCOL_WHITE);

    bool ok = false;
    fs::File file = SD.open(path, FILE_WRITE);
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
        nextShotNum++;
        Serial.printf("[Screenshot] Saved %s (%u bytes, %lu ms)\n",
                      path, (unsigned)pngLen, (unsigned long)elapsed);
        showScreenshotBadge("OK!", 0x03E0, TCOL_WHITE);
    } else {
        Serial.printf("[Screenshot] Failed to write %s to SD card.\n", path);
        showScreenshotBadge("ERR", 0xE945, TCOL_WHITE);
    }

    delay(300);
    renderHUD();
    return ok;
}

// -----------------------------------------------------------------------------
// Touchscreen Interaction Handler
// -----------------------------------------------------------------------------
void handleTouch() {
    uint16_t tx, ty;
    bool touched = lcd.getTouch(&tx, &ty);

    if (!touched) {
        isTouching = false;
        prevTouchX = -1;
        prevTouchY = -1;
        lastBuiltTileX = -1;
        lastBuiltTileY = -1;
        return;
    }

    // 0. Modal LOAD / BUDGET Dialogs capture all touch input while open
    if (showLoadDialog) {
        if (!isTouching) {
            handleLoadDialogTouch(tx, ty);
        }
        isTouching = true;
        return;
    }
    if (showBudgetDialog) {
        if (!isTouching) {
            handleBudgetDialogTouch(tx, ty);
        }
        isTouching = true;
        return;
    }

    // 1. Touch on Top HUD
    if (ty < HUD_H) {
        if (!isTouching) {
            // PNG/PRC badge -> Save 800x480 PNG screenshot to MicroSD
            if (tx >= 372 && tx <= 404) {
                saveScreenshotToSD();
            }
            // TAX / BUDGET button -> Open Budget modal dialog
            else if (tx >= 442 && tx <= 498) {
                openBudgetDialog();
            }
            // MAP toggle button
            else if (tx >= 502 && tx <= 554) {
                showMinimap = !showMinimap;
                minimapBaseDirty = true;
                renderHUD();
                renderViewport();
            }
            // SPEED toggle button
            else if (tx >= 558 && tx <= 614) {
                currentSpeed = (GameSpeed)((currentSpeed + 1) % 3);
                int16_t mSpeed = (currentSpeed == SPEED_PAUSE) ? 0 : (currentSpeed == SPEED_FAST ? 3 : 2);
                engine.setSimSpeed(mSpeed);
                renderHUD();
            }
            // SAVE button
            else if (tx >= 618 && tx <= 672) {
                bool ok = engine.saveCity(getActiveFS(), "/city.cty");
                LovyanGFX& g = canvas();
                g.fillRect(618, 5, 54, 26, ok ? 0x03E0 : 0xE945);
                g.setTextSize(1);
                g.setTextColor(TCOL_WHITE, ok ? 0x03E0 : 0xE945);
                g.setCursor(624, 14);
                g.print(ok ? "SAVED" : "ERR");
                presentRect(618, 5, 54, 26);
                delay(200);
                renderHUD();
            }
            // LOAD button -> Open multi-file selection dialog
            else if (tx >= 676 && tx <= 732) {
                openLoadDialog();
            }
            // UNDO button (next to LOAD)
            else if (tx >= 736 && tx <= 794) {
                bool undone = engine.undoLastAction();
                if (undone) {
                    lastBuiltTileX = -1;
                    lastBuiltTileY = -1;
                    LovyanGFX& g = canvas();
                    g.fillRect(736, 5, 58, 26, 0x03E0);
                    g.setTextSize(1);
                    g.setTextColor(TCOL_WHITE, 0x03E0);
                    g.setCursor(742, 14);
                    g.print("UNDONE");
                    presentRect(736, 5, 58, 26);
                    delay(150);
                    minimapBaseDirty = true;
                    renderHUD();
                    renderViewport();
                }
            }
        }
        isTouching = true;
        return;
    }

    // 2. Touch on Left Toolbar
    if (tx < TOOLBAR_W) {
        if (!isTouching) {
            int relY = ty - HUD_H - 2;
            if (relY >= 0) {
                int clickedIdx = relY / TOOL_BTN_H;
                if (clickedIdx >= 0 && clickedIdx < NUM_TOOLS) {
                    selectedToolIdx = clickedIdx;
                    renderToolbar();
                }
            }
        }
        isTouching = true;
        return;
    }

    // 3. Touch on Minimap Window (if open)
    if (showMinimap) {
        if (tx >= MINIMAP_X && tx <= MINIMAP_X + MINIMAP_W &&
            ty >= MINIMAP_Y && ty <= MINIMAP_Y + MINIMAP_H) {
            // Check close button [X]
            if (tx >= MINIMAP_X + MINIMAP_W - 20 && ty <= MINIMAP_Y + MINIMAP_MAP_OY) {
                showMinimap = false;
                renderHUD();
                renderViewport();
                isTouching = true;
                return;
            }
            // Check fire coverage overlay toggle button [FIR]
            if (!isTouching && tx >= MINIMAP_X + MINIMAP_W - 170 &&
                tx < MINIMAP_X + MINIMAP_W - 140 && ty <= MINIMAP_Y + MINIMAP_MAP_OY) {
                minimapMode = (minimapMode == MINIMAP_FIRE) ? MINIMAP_NORMAL : MINIMAP_FIRE;
                minimapBaseDirty = true;
                renderMinimap(true);
                isTouching = true;
                return;
            }
            // Check crime overlay toggle button [CRM]
            if (!isTouching && tx >= MINIMAP_X + MINIMAP_W - 140 &&
                tx < MINIMAP_X + MINIMAP_W - 110 && ty <= MINIMAP_Y + MINIMAP_MAP_OY) {
                minimapMode = (minimapMode == MINIMAP_CRIME) ? MINIMAP_NORMAL : MINIMAP_CRIME;
                minimapBaseDirty = true;
                renderMinimap(true);
                isTouching = true;
                return;
            }
            // Check pollution overlay toggle button [POL]
            if (!isTouching && tx >= MINIMAP_X + MINIMAP_W - 110 &&
                tx < MINIMAP_X + MINIMAP_W - 80 && ty <= MINIMAP_Y + MINIMAP_MAP_OY) {
                minimapMode = (minimapMode == MINIMAP_POLLUTION) ? MINIMAP_NORMAL : MINIMAP_POLLUTION;
                minimapBaseDirty = true;
                renderMinimap(true);
                isTouching = true;
                return;
            }
            // Check traffic overlay toggle button [TRF]
            if (!isTouching && tx >= MINIMAP_X + MINIMAP_W - 80 &&
                tx < MINIMAP_X + MINIMAP_W - 50 && ty <= MINIMAP_Y + MINIMAP_MAP_OY) {
                minimapMode = (minimapMode == MINIMAP_TRAFFIC) ? MINIMAP_NORMAL : MINIMAP_TRAFFIC;
                minimapBaseDirty = true;
                renderMinimap(true);
                isTouching = true;
                return;
            }
            // Check power grid overlay toggle button [PWR]
            if (!isTouching && tx >= MINIMAP_X + MINIMAP_W - 50 &&
                tx < MINIMAP_X + MINIMAP_W - 20 && ty <= MINIMAP_Y + MINIMAP_MAP_OY) {
                minimapMode = (minimapMode == MINIMAP_POWER) ? MINIMAP_NORMAL : MINIMAP_POWER;
                minimapBaseDirty = true;
                renderMinimap(true);
                isTouching = true;
                return;
            }
            // Jump camera to touched minimap location (map canvas only, not header bar)
            if (ty >= MINIMAP_Y + MINIMAP_MAP_OY) {
                int relX = (tx - (MINIMAP_X + MINIMAP_MAP_OX)) / 2;
                int relY = (ty - (MINIMAP_Y + MINIMAP_MAP_OY)) / 2;
                camX = constrain(relX - (VIEW_TILES_X / 2), 0, WORLD_X - VIEW_TILES_X);
                camY = constrain(relY - (VIEW_TILES_Y / 2), 0, WORLD_Y - VIEW_TILES_Y);
                renderViewport();
            }
            isTouching = true;
            return;
        }
    }

    // 4. Touch on Map Viewport
    if (tx >= VIEW_X && ty >= VIEW_Y) {
        SimTool tool = TOOLS[selectedToolIdx].tool;

        // Tool: PAN / VIEW (Drag camera)
        if (tool == TOOL_NONE) {
            if (isTouching && prevTouchX >= 0 && prevTouchY >= 0) {
                int dx = (prevTouchX - tx) / TILE_SZ;
                int dy = (prevTouchY - ty) / TILE_SZ;

                if (dx != 0 || dy != 0) {
                    camX = constrain(camX + dx, 0, WORLD_X - VIEW_TILES_X);
                    camY = constrain(camY + dy, 0, WORLD_Y - VIEW_TILES_Y);
                    prevTouchX = tx;
                    prevTouchY = ty;
                    renderViewport();
                }
            } else {
                prevTouchX = tx;
                prevTouchY = ty;

                int x = camX + ((tx - VIEW_X) / TILE_SZ);
                int y = camY + ((ty - VIEW_Y) / TILE_SZ);
                auto t=engine.getTileRaw(x,y);
                Serial.print("map ");
                Serial.print(y);
                Serial.print(" ");
                Serial.print(x);
                Serial.print(" ");
                if (t&PWRBIT) Serial.print("P");
                if (t&ZONEBIT) Serial.print("Z");
                if (t&ANIMBIT) Serial.print("A");
                if (t&BULLBIT) Serial.print("B");
                if (t&BURNBIT) Serial.print("F");
                if (t&CONDBIT) Serial.print("C");

                Serial.printf(" %X %d\n",t&0xff00,t&LOMASK);
            }
        }
        // Building Tools: Tap or Drag to Build
        else {
            int tileX = camX + ((tx - VIEW_X) / TILE_SZ);
            int tileY = camY + ((ty - VIEW_Y) / TILE_SZ);

            if (tileX >= 0 && tileX < WORLD_X && tileY >= 0 && tileY < WORLD_Y) {
                // Prevent duplicate build on exact same tile during drag
                if (tileX != lastBuiltTileX || tileY != lastBuiltTileY) {
                    if (engine.buildTool(tool, tileX, tileY)) {
                        lastBuiltTileX = tileX;
                        lastBuiltTileY = tileY;
                        minimapBaseDirty = true;
                        renderHUD();
                        renderViewport();
                    }
                }
            }
        }
    }

    isTouching = true;
}

// -----------------------------------------------------------------------------
// Arduino Setup & Main Loop (Single-Threaded)
// -----------------------------------------------------------------------------
static void onCityMessage(MessageNumber mesgNum, int16_t x, int16_t y,
                          bool picture, bool important) {
    static const char* const kMonths[12] = {
        "Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec"
    };
    const CityStats& s = engine.getStats();
    const char* text = MicropolisEngine::getMessageText(mesgNum);
    (void)picture;

    snprintf(lastAdvisorMsg, sizeof(lastAdvisorMsg), "%s", text);
    lastAdvisorMs = millis();

    if (x >= 0 && y >= 0) {
        Serial.printf("[Micropolis %u %s] (#%d)%s %s @(%d,%d)\n",
                      (unsigned)s.year,
                      kMonths[s.month % 12],
                      (int)mesgNum,
                      important ? " [!]" : "",
                      text,
                      (int)x, (int)y);
    } else {
        Serial.printf("[Micropolis %u %s] (#%d)%s %s\n",
                      (unsigned)s.year,
                      kMonths[s.month % 12],
                      (int)mesgNum,
                      important ? " [!]" : "",
                      text);
    }
}

SPIClass spiSD(FSPI);
void setup() {
    Serial.begin(115200);
    delay(200);
    Serial.println("\n[Micropolis] Initializing CYD ESP32-8048S043...");

    // Initialize LovyanGFX RGB Display & Touch
    lcd.init();
    lcd.setBrightness(255);
    lcd.fillScreen(TCOL_BLACK);

    // Splash Screen
    lcd.setTextSize(2);
    lcd.setTextColor(0x5FE0, TCOL_BLACK);
    lcd.setCursor(200, 190);
    lcd.print("MICROPOLIS ESP32");
    lcd.setTextSize(1);
    lcd.setTextColor(TCOL_WHITE, TCOL_BLACK);
    lcd.setCursor(220, 230);
    lcd.print("Micropolis for CYD ESP32-8048S043");
    lcd.setCursor(260, 255);
    lcd.print("Initializing Engine & PSRAM...");

    // Initialize Storage (mount both MicroSD and LittleFS so LittleFS fallback always works)
    spiSD.begin(12, 13, 11, 10); // SCK=12, MISO=13, MOSI=11, CS=10
    if (SD.begin(10, spiSD, 20000000)) {
        hasSDCard = true;
        Serial.println("[Storage] MicroSD Card Mounted");
    } else {
        hasSDCard = false;
        Serial.println("[Storage] MicroSD not mounted. Falling back to LittleFS.");
    }
    if (LittleFS.begin(true)) {
        Serial.println("[Storage] LittleFS Mounted (Internal Flash)");
    } else {
        Serial.println("[Storage] LittleFS Mount Failed");
    }

    // Load tiles.png into Octal PSRAM (unified fs::FS* API matching P4 edition)
    fs::FS* sdPtr = hasSDCard ? (fs::FS*)&SD : nullptr;
    lcd.setCursor(240, 280);
    lcd.print("Loading tiles.png...");
    bool tilesOk = tileMgr.init(lcd, sdPtr);
    if (tilesOk) {
        Serial.println("[Tiles] tiles.png loaded successfully into PSRAM!");
    } else {
        Serial.println("[Tiles] Using procedural tile renderer fallback.");
    }

    // Load sprites.png (or /sprites/obj*-*.png) into Octal PSRAM
    lcd.setCursor(240, 300);
    lcd.print("Loading sprites.png...");
    bool spritesOk = spriteMgr.init(lcd, sdPtr);
    if (spritesOk) {
        Serial.printf("[Sprites] Loaded %d PNG frames into PSRAM!\n", spriteMgr.getLoadedFrameCount());
    } else {
        Serial.println("[Sprites] Using procedural sprite renderer fallback.");
    }

    // Allocate Plan B 800x480 full-screen offscreen PSRAM backbuffer (768 KB)
    ensureScreenSprite();

    // Register Serial message handler & initialize Simulation Engine with hardware RNG seed
    engine.setMessageCallback(onCityMessage);
    engine.initNewCity(esp_random());

    delay(800);
    lcd.fillScreen(TCOL_BLACK);

    // Initial Full Render into screenSprite -> Single Atomic Blit
    renderHUD(false);
    renderToolbar(false);
    renderViewport(false);
    presentRect(0, 0, SCREEN_W, SCREEN_H);

    Serial.printf("[Micropolis] Ready! Free PSRAM: %u KB, View: %dx%d tiles (Backbuffer=%s)\n",
                  (unsigned)(ESP.getFreePsram() / 1024), VIEW_TILES_X, VIEW_TILES_Y,
                  screenSpriteReady ? "ON" : "DIRECT");
}

void loop() {
    handleTouch();

    // Pause simulation and background redraws while modal dialogs are active
    if (showLoadDialog || showBudgetDialog) {
        delay(10);
        return;
    }

    uint32_t now = millis();

    // Simulation step tick (single-threaded, speed-controlled)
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

    // Sprite movement tick (smooth ~12.5 Hz normal / ~25 Hz fast)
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

    // Unpowered zone LIGHTNINGBOLT blink toggle (~500ms half-period, active even when paused)
    bool blinkNow = ((now / 500) & 1) != 0;
    bool blinkChanged = (blinkNow != unpoweredBlinkOn);
    if (blinkChanged) {
        unpoweredBlinkOn = blinkNow;
        if (showMinimap && (minimapMode == MINIMAP_POWER ||
                            (minimapMode == MINIMAP_FIRE && engine.getFirePop() > 0))) {
            minimapBaseDirty = true;
        }
    }

    // Throttle full 120x100 minimap terrain rebuilds to 400ms while simulation runs
    static uint32_t lastMinimapBaseMs = 0;
    if (showMinimap && currentSpeed != SPEED_PAUSE && (now - lastMinimapBaseMs >= 400)) {
        lastMinimapBaseMs = now;
        minimapBaseDirty = true;
    }

    // Periodic tile animation, viewport refresh & HUD update (~5 Hz)
    static uint32_t lastFrameUpdate = 0;
    if (now - lastFrameUpdate >= 200) {
        lastFrameUpdate = now;

        if (currentSpeed != SPEED_PAUSE) {
            engine.animateTiles();
        }

        renderHUD();
        if (!isTouching) {
            renderViewport();
        }
    } else if ((spritesMoved || blinkChanged) && !isTouching) {
        if (blinkChanged && engine.getStats().powerShortage) {
            renderHUD();
        }
        renderViewport();
    }

    delay(10); // ~100 Hz touch sampling
}
