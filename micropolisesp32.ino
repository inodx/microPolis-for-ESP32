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
const int HUD_H = 36;
const int TOOLBAR_W = 124;
const int VIEW_X = TOOLBAR_W;
const int VIEW_Y = HUD_H;
const int VIEW_W = 800 - TOOLBAR_W; // 676 px
const int VIEW_H = 480 - HUD_H;     // 444 px

const int TILE_SZ = 16;
const int VIEW_TILES_X = VIEW_W / TILE_SZ; // 42 tiles
const int VIEW_TILES_Y = VIEW_H / TILE_SZ; // 27 tiles

// Camera Viewport in Map Coordinates (0..120, 0..100)
int16_t camX = 40;
int16_t camY = 36;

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
    { TOOL_NONE,          "✋ PAN / VIEW",  "FREE",   0xFFFF },
    { TOOL_BULLDOZER,     "🚜 BULLDOZER",   "$1",     0xFD20 },
    { TOOL_ROAD,          "🛣️ ROAD",        "$10",    TCOL_ROAD_LINE },
    { TOOL_POWERLINE,     "⚡ POWER LINE",   "$5",     TCOL_WIRE_SPARK },
    { TOOL_RAIL,          "🚆 RAILWAY",     "$20",    TCOL_RAIL_STEEL },
    { TOOL_RESIDENTIAL,   "🏠 RESIDENTIAL", "$100",   0x5FE0 },
    { TOOL_COMMERCIAL,    "🏢 COMMERCIAL",  "$100",   0x4DDF },
    { TOOL_INDUSTRIAL,    "🏭 INDUSTRIAL",  "$100",   0xFCA0 },
    { TOOL_COAL_POWER,    "⚡ COAL PLANT",   "$3000",  0xBDF7 },
    { TOOL_NUCLEAR_POWER, "☢️ NUCLEAR",     "$5000",  0xAD7F },
    { TOOL_FIRESTATION,   "🚒 FIRE DEPT",   "$500",   TCOL_FIRE_RED },
    { TOOL_POLICESTATION, "👮 POLICE DEPT", "$500",   TCOL_POLICE_BLUE },
    { TOOL_PARK,          "🌳 CITY PARK",   "$10",    0x3FE0 },
    { TOOL_STADIUM,       "🏟️ STADIUM",     "$3000",  0x67E8 },
    { TOOL_SEAPORT,       "⚓ SEAPORT",     "$3000",  0x5EBF },
    { TOOL_AIRPORT,       "✈️ AIRPORT",     "$10000", 0xE71C }
};
const int NUM_TOOLS = sizeof(TOOLS) / sizeof(TOOLS[0]);
const int TOOL_BTN_H = (480 - HUD_H) / NUM_TOOLS; // 27 px per button (16 tools fit within 444 px)
int selectedToolIdx = 0; // Default to PAN

// -----------------------------------------------------------------------------
// Helper: Tool Footprint for Multi-Tile Zones
// -----------------------------------------------------------------------------
void getToolFootprint(SimTool tool, int& w, int& h) {
    switch (tool) {
        case TOOL_RESIDENTIAL:
        case TOOL_COMMERCIAL:
        case TOOL_INDUSTRIAL:
        case TOOL_FIRESTATION:
        case TOOL_POLICESTATION:
            w = 3; h = 3; break;
        case TOOL_COAL_POWER:
        case TOOL_NUCLEAR_POWER:
        case TOOL_STADIUM:
        case TOOL_SEAPORT:
            w = 4; h = 4; break;
        case TOOL_AIRPORT:
            w = 6; h = 6; break;
        default:
            w = 1; h = 1; break;
    }
}

// -----------------------------------------------------------------------------
// UI Renderers
// -----------------------------------------------------------------------------

// Top Status Bar (HUD)
void renderHUD() {
    const CityStats& s = engine.getStats();

    lcd.fillRect(0, 0, 800, HUD_H, 0x18C3);
    lcd.drawFastHLine(0, HUD_H - 1, 800, 0x52AA);
    lcd.setTextSize(1);

    // Title
    lcd.setTextColor(0x5FE0, 0x18C3);
    lcd.setCursor(6, 10);
    lcd.print("MICROPOLIS ESP32");

    static const char* MONTHS[] = { "Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec" };
    lcd.setTextColor(TCOL_WHITE, 0x18C3);
    lcd.setCursor(104, 10);
    lcd.printf("%s %d", MONTHS[s.month % 12], s.year);

    // Funds
    lcd.setCursor(160, 10);
    lcd.setTextColor(0x5FE0, 0x18C3);
    lcd.printf("$%d", (int)s.totalFunds);

    // Population
    lcd.setCursor(222, 10);
    lcd.setTextColor(TCOL_WHITE, 0x18C3);
    lcd.printf("Pop:%d", (int)s.totalPop);

    // RCI Demand Meters
    int rciX = 296;
    lcd.setCursor(rciX, 10);
    lcd.print("RCI:");

    // Res Bar
    int rH = map(constrain(s.resValve, -2000, 2000), -2000, 2000, 1, 16);
    lcd.drawRect(rciX + 26, 8, 12, 18, 0x4208);
    lcd.fillRect(rciX + 27, 25 - rH, 10, rH, 0x3E86);

    // Com Bar (Canonical Micropolis comValve range: -1500..+1500)
    int cH = map(constrain(s.comValve, -1500, 1500), -1500, 1500, 1, 16);
    lcd.drawRect(rciX + 41, 8, 12, 18, 0x4208);
    lcd.fillRect(rciX + 42, 25 - cH, 10, cH, 0x4DDF);

    // Ind Bar (Canonical Micropolis indValve range: -1500..+1500)
    int iH = map(constrain(s.indValve, -1500, 1500), -1500, 1500, 1, 16);
    lcd.drawRect(rciX + 56, 8, 12, 18, 0x4208);
    lcd.fillRect(rciX + 57, 25 - iH, 10, iH, 0xFCA0);

    // Tileset Indicator (PNG vs PRC)
    if (tileMgr.hasTileSheet()) {
        lcd.fillRect(374, 8, 28, 18, 0x03E0);
        lcd.setTextColor(TCOL_WHITE, 0x03E0);
        lcd.setCursor(379, 12);
        lcd.print("PNG");
    } else {
        lcd.fillRect(374, 8, 28, 18, 0x4208);
        lcd.setTextColor(0xFD20, 0x4208);
        lcd.setCursor(379, 12);
        lcd.print("PRC");
    }

    // Power Shortage Warning Badge (blinks when grid exceeds plant capacity)
    if (s.powerShortage) {
        uint16_t pwrBg = unpoweredBlinkOn ? 0xF800 : 0x6000;
        uint16_t pwrFg = unpoweredBlinkOn ? 0xFFE0 : TCOL_WHITE;
        lcd.fillRect(406, 8, 32, 18, pwrBg);
        lcd.drawRect(406, 8, 32, 18, 0xFFE0);
        lcd.setTextColor(pwrFg, pwrBg);
        lcd.setCursor(410, 12);
        lcd.print("PWR!");
    }

    // Touch Action Buttons on HUD
    auto drawBtn = [](int x, int y, int w, int h, const char* txt, uint16_t bg, uint16_t fg) {
        lcd.fillRect(x, y, w, h, bg);
        lcd.drawRect(x, y, w, h, 0x8410);
        lcd.setTextColor(fg, bg);
        lcd.setCursor(x + 6, y + 9);
        lcd.print(txt);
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
}

// Left Toolbar
void renderToolbar() {
    lcd.fillRect(0, HUD_H, TOOLBAR_W, 480 - HUD_H, 0x10A2);
    lcd.drawFastVLine(TOOLBAR_W - 1, HUD_H, 480 - HUD_H, 0x52AA);
    lcd.setTextSize(1);

    for (int i = 0; i < NUM_TOOLS; i++) {
        int by = HUD_H + (i * TOOL_BTN_H) + 2;
        bool isSel = (i == selectedToolIdx);

        uint16_t bg = isSel ? 0x2B85 : 0x18C3;
        uint16_t border = isSel ? 0xFFE0 : 0x4208;

        lcd.fillRect(2, by, TOOLBAR_W - 4, TOOL_BTN_H - 2, bg);
        lcd.drawRect(2, by, TOOLBAR_W - 4, TOOL_BTN_H - 2, border);

        // Tool Icon / Name
        lcd.setTextColor(TOOLS[i].iconColor, bg);
        lcd.setCursor(6, by + 3);
        lcd.print(TOOLS[i].label);

        // Tool Cost
        lcd.setTextColor(0x9CD3, bg);
        lcd.setCursor(8, by + 14);
        lcd.print(TOOLS[i].cost);
    }
}

// Main Viewport (676 x 444 px, 42 x 27 tiles of 16x16)
void renderViewport() {
    lcd.startWrite();
    for (int vy = 0; vy < VIEW_TILES_Y; vy++) {
        for (int vx = 0; vx < VIEW_TILES_X; vx++) {
            int wx = camX + vx;
            int wy = camY + vy;

            int px = VIEW_X + (vx * TILE_SZ);
            int py = VIEW_Y + (vy * TILE_SZ);

            uint16_t tileRaw = engine.getTileRaw(wx, wy);
            tileMgr.drawTile(lcd, px, py, tileRaw, unpoweredBlinkOn);
        }
    }

    // Overlay dynamic sprites (PNG from PSRAM with per-frame procedural fallback)
    spriteMgr.drawAllSprites(lcd, engine.getSprites(), engine.getMaxSprites(),
                             camX, camY, VIEW_X, VIEW_Y,
                             VIEW_TILES_X * TILE_SZ, VIEW_TILES_Y * TILE_SZ);
    lcd.endWrite();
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

// Floating Full Minimap Window (Offscreen double-buffered pushSprite)
void renderMinimap(bool forceRebuildBase = false) {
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

    // Single atomic transfer to RGB framebuffer (eliminates scanline tearing & clear flicker)
    minimapSprite.pushSprite(MINIMAP_X, MINIMAP_Y);
}

// Modal LOAD City File-Selection Dialog
void renderLoadDialog() {
    if (!showLoadDialog) return;

    int totalPages = (loadFileCount + LOAD_ROWS_PER_PAGE - 1) / LOAD_ROWS_PER_PAGE;
    if (totalPages < 1) totalPages = 1;
    if (loadPage >= totalPages) loadPage = totalPages - 1;
    if (loadPage < 0) loadPage = 0;

    // Dialog shadow & frame
    lcd.fillRect(LOAD_DLG_X + 4, LOAD_DLG_Y + 4, LOAD_DLG_W, LOAD_DLG_H, 0x0000);
    lcd.fillRect(LOAD_DLG_X, LOAD_DLG_Y, LOAD_DLG_W, LOAD_DLG_H, 0x0841);
    lcd.drawRect(LOAD_DLG_X, LOAD_DLG_Y, LOAD_DLG_W, LOAD_DLG_H, TCOL_WHITE);
    lcd.drawRect(LOAD_DLG_X + 1, LOAD_DLG_Y + 1, LOAD_DLG_W - 2, LOAD_DLG_H - 2, 0x52AA);

    // Title Bar
    lcd.fillRect(LOAD_DLG_X + 2, LOAD_DLG_Y + 2, LOAD_DLG_W - 4, LOAD_HDR_H - 2, 0x2965);
    lcd.setTextSize(1);
    lcd.setTextColor(TCOL_WHITE, 0x2965);
    lcd.setCursor(LOAD_DLG_X + 10, LOAD_DLG_Y + 10);
    lcd.printf("LOAD CITY (.cty) - %s (%d)", hasSDCard ? "SD" : "LittleFS", loadFileCount);

    // Close [X] button
    int closeX = LOAD_DLG_X + LOAD_DLG_W - 28;
    int closeY = LOAD_DLG_Y + 4;
    lcd.fillRect(closeX, closeY, 22, 20, 0xE945);
    lcd.drawRect(closeX, closeY, 22, 20, TCOL_WHITE);
    lcd.setTextColor(TCOL_WHITE, 0xE945);
    lcd.setCursor(closeX + 8, closeY + 6);
    lcd.print("X");

    // File List Area
    if (loadFileCount == 0) {
        lcd.setTextColor(0xFD20, 0x0841);
        lcd.setCursor(LOAD_DLG_X + 95, LOAD_LIST_Y + 95);
        lcd.print("No .cty files found in / or /cities");
        lcd.setTextColor(0x9CD3, 0x0841);
        lcd.setCursor(LOAD_DLG_X + 115, LOAD_LIST_Y + 118);
        lcd.print("Press SAVE first to create /city.cty");
    } else {
        int startIdx = loadPage * LOAD_ROWS_PER_PAGE;
        for (int r = 0; r < LOAD_ROWS_PER_PAGE; r++) {
            int idx = startIdx + r;
            if (idx >= loadFileCount) break;

            int ry = LOAD_LIST_Y + (r * LOAD_ROW_H);
            bool isSel = (idx == loadSelectedIdx);
            uint16_t rowBg = isSel ? 0x2B85 : ((r & 1) ? 0x18C3 : 0x10A2);
            uint16_t rowBorder = isSel ? 0xFFE0 : 0x3186;

            lcd.fillRect(LOAD_DLG_X + 8, ry, LOAD_DLG_W - 16, LOAD_ROW_H - 2, rowBg);
            lcd.drawRect(LOAD_DLG_X + 8, ry, LOAD_DLG_W - 16, LOAD_ROW_H - 2, rowBorder);

            // File path label
            lcd.setTextColor(isSel ? 0xFFE0 : TCOL_WHITE, rowBg);
            lcd.setCursor(LOAD_DLG_X + 16, ry + 10);
            lcd.print(loadFiles[idx].label);

            // File size / format indicator on right
            const char* badge = "INVALID";
            uint16_t badgeCol = 0xF800;
            if (loadFiles[idx].size == CTY_FILE_SIZE) {
                badge = "27,120 B";
                badgeCol = 0x5FE0;
            } else if (loadFiles[idx].size == CTY_FILE_SIZE + CTY_MACBINARY_HEADER_SIZE) {
                badge = "Mac .cty";
                badgeCol = 0x4DDF;
            }
            lcd.setTextColor(badgeCol, rowBg);
            lcd.setCursor(LOAD_DLG_X + LOAD_DLG_W - 76, ry + 10);
            lcd.print(badge);
        }
    }

    // Footer separator
    lcd.drawFastHLine(LOAD_DLG_X + 8, LOAD_FOOTER_Y - 8, LOAD_DLG_W - 16, 0x52AA);

    auto drawDlgBtn = [](int x, int y, int w, int h, const char* txt, uint16_t bg, uint16_t fg, uint16_t border) {
        lcd.fillRect(x, y, w, h, bg);
        lcd.drawRect(x, y, w, h, border);
        lcd.setTextColor(fg, bg);
        int txtW = (int)strlen(txt) * 6;
        lcd.setCursor(x + (w - txtW) / 2, y + (h - 8) / 2);
        lcd.print(txt);
    };

    bool canPrev = (loadPage > 0);
    bool canNext = (loadPage + 1 < totalPages);
    drawDlgBtn(LOAD_DLG_X + 8, LOAD_FOOTER_Y, 68, 30, "< PREV",
               canPrev ? 0x2965 : 0x18C3, canPrev ? TCOL_WHITE : 0x6B4D, canPrev ? 0x8410 : 0x3186);

    lcd.setTextColor(TCOL_WHITE, 0x0841);
    lcd.setCursor(LOAD_DLG_X + 84, LOAD_FOOTER_Y + 11);
    lcd.printf("%d/%d", loadPage + 1, totalPages);

    drawDlgBtn(LOAD_DLG_X + 116, LOAD_FOOTER_Y, 68, 30, "NEXT >",
               canNext ? 0x2965 : 0x18C3, canNext ? TCOL_WHITE : 0x6B4D, canNext ? 0x8410 : 0x3186);

    drawDlgBtn(LOAD_DLG_X + 296, LOAD_FOOTER_Y, 80, 30, "CANCEL", 0x4208, TCOL_WHITE, 0x8410);

    bool canLoad = (loadSelectedIdx >= 0 && loadSelectedIdx < loadFileCount && loadFiles[loadSelectedIdx].validSize);
    drawDlgBtn(LOAD_DLG_X + 384, LOAD_FOOTER_Y, 88, 30, "LOAD",
               canLoad ? 0x03E0 : 0x18C3, canLoad ? TCOL_WHITE : 0x6B4D, canLoad ? TCOL_WHITE : 0x3186);
}

void openLoadDialog() {
    scanCityFiles();
    showLoadDialog = true;
    renderLoadDialog();
}

void closeLoadDialog() {
    showLoadDialog = false;
    renderHUD();
    renderToolbar();
    renderViewport();
    if (showMinimap) renderMinimap();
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
                renderHUD();
                renderToolbar();
                renderViewport();
                if (showMinimap) renderMinimap(true);

                lcd.fillRect(676, 5, 56, 26, ok ? 0x03E0 : 0xE945);
                lcd.setTextColor(TCOL_WHITE);
                lcd.setCursor(682, 14);
                lcd.print(ok ? "LOADED" : "ERR");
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

    const CityStats& s = engine.getStats();
    BudgetSummary b = engine.getBudgetSummary();

    // Shadow & frame
    lcd.fillRect(BDG_DLG_X + 4, BDG_DLG_Y + 4, BDG_DLG_W, BDG_DLG_H, 0x0000);
    lcd.fillRect(BDG_DLG_X, BDG_DLG_Y, BDG_DLG_W, BDG_DLG_H, 0x0841);
    lcd.drawRect(BDG_DLG_X, BDG_DLG_Y, BDG_DLG_W, BDG_DLG_H, TCOL_WHITE);
    lcd.drawRect(BDG_DLG_X + 1, BDG_DLG_Y + 1, BDG_DLG_W - 2, BDG_DLG_H - 2, 0x52AA);

    // Header bar
    lcd.fillRect(BDG_DLG_X + 2, BDG_DLG_Y + 2, BDG_DLG_W - 4, BDG_HDR_H - 2, 0x2965);
    lcd.setTextSize(1);
    lcd.setTextColor(TCOL_WHITE, 0x2965);
    lcd.setCursor(BDG_DLG_X + 10, BDG_DLG_Y + 10);
    lcd.printf("%s - %u", b.budgetPending ? "ANNUAL BUDGET REVIEW" : "CITY BUDGET", (unsigned)s.year);

    // Close [X] button
    int closeX = BDG_DLG_X + BDG_DLG_W - 28;
    int closeY = BDG_DLG_Y + 4;
    lcd.fillRect(closeX, closeY, 22, 20, 0xE945);
    lcd.drawRect(closeX, closeY, 22, 20, TCOL_WHITE);
    lcd.setTextColor(TCOL_WHITE, 0xE945);
    lcd.setCursor(closeX + 8, closeY + 6);
    lcd.print("X");

    auto drawBtn = [](int x, int y, int w, int h, const char* txt, uint16_t bg, uint16_t fg, uint16_t border) {
        lcd.fillRect(x, y, w, h, bg);
        lcd.drawRect(x, y, w, h, border);
        lcd.setTextColor(fg, bg);
        int txtW = (int)strlen(txt) * 6;
        lcd.setCursor(x + (w - txtW) / 2, y + (h - 8) / 2);
        lcd.print(txt);
    };

    // Tax Rate Row (0..20%)
    lcd.fillRect(BDG_DLG_X + 10, BDG_TAX_Y, BDG_DLG_W - 20, 30, 0x18C3);
    lcd.drawRect(BDG_DLG_X + 10, BDG_TAX_Y, BDG_DLG_W - 20, 30, 0x4208);
    lcd.setTextColor(0xFFE0, 0x18C3);
    lcd.setCursor(BDG_DLG_X + 20, BDG_TAX_Y + 11);
    lcd.print("TAX RATE");

    drawBtn(BDG_DLG_X + 130, BDG_TAX_Y + 3, 34, 24, "-", 0x2965, TCOL_WHITE, 0x8410);
    lcd.setTextColor(TCOL_WHITE, 0x18C3);
    lcd.setCursor(BDG_DLG_X + 174, BDG_TAX_Y + 11);
    lcd.printf("%2d%%", (int)s.cityTax);
    drawBtn(BDG_DLG_X + 206, BDG_TAX_Y + 3, 34, 24, "+", 0x2965, TCOL_WHITE, 0x8410);

    lcd.setTextColor(0x5FE0, 0x18C3);
    lcd.setCursor(BDG_DLG_X + 260, BDG_TAX_Y + 11);
    lcd.printf("Est. Tax: +$%ld", (long)b.taxFund);

    // Department Funding Rows (Road & Rail, Fire Dept, Police Dept)
    auto drawFundRow = [&](int ry, const char* label, int16_t pct, int32_t spend, int32_t req, uint16_t barCol) {
        lcd.fillRect(BDG_DLG_X + 10, ry, BDG_DLG_W - 20, 32, 0x10A2);
        lcd.drawRect(BDG_DLG_X + 10, ry, BDG_DLG_W - 20, 32, 0x3186);

        lcd.setTextColor(TCOL_WHITE, 0x10A2);
        lcd.setCursor(BDG_DLG_X + 18, ry + 12);
        lcd.print(label);

        drawBtn(BDG_DLG_X + 130, ry + 4, 34, 24, "-10", 0x2965, TCOL_WHITE, 0x8410);
        lcd.setTextColor(0xFFE0, 0x10A2);
        lcd.setCursor(BDG_DLG_X + 170, ry + 12);
        lcd.printf("%3d%%", (int)pct);
        drawBtn(BDG_DLG_X + 206, ry + 4, 34, 24, "+10", 0x2965, TCOL_WHITE, 0x8410);

        // Progress bar
        int barX = BDG_DLG_X + 250;
        int barY = ry + 10;
        int barW = 84;
        lcd.fillRect(barX, barY, barW, 12, 0x18C3);
        lcd.drawRect(barX, barY, barW, 12, 0x52AA);
        int fillW = ((int)pct * (barW - 2)) / 100;
        if (fillW > 0) {
            lcd.fillRect(barX + 1, barY + 1, fillW, 10, barCol);
        }

        // Spend / Required text
        lcd.setTextColor(0xDF1B, 0x10A2);
        lcd.setCursor(BDG_DLG_X + 342, ry + 12);
        lcd.printf("$%ld / $%ld", (long)spend, (long)req);
    };

    drawFundRow(BDG_ROW0_Y, "ROADS & RAIL", s.roadPercent,   b.roadSpend,   b.roadFund,   0xFCA0);
    drawFundRow(BDG_ROW1_Y, "FIRE DEPT",    s.firePercent,   b.fireSpend,   b.fireFund,   0xF800);
    drawFundRow(BDG_ROW2_Y, "POLICE DEPT",  s.policePercent, b.policeSpend, b.policeFund, 0x4DDF);

    // Financial Summary Box
    int32_t totalSpend = b.roadSpend + b.fireSpend + b.policeSpend;
    int32_t projectedFunds = s.totalFunds + b.cashFlow;
    if (projectedFunds < 0) projectedFunds = 0;

    lcd.fillRect(BDG_DLG_X + 10, BDG_SUM_Y, BDG_DLG_W - 20, 100, 0x1082);
    lcd.drawRect(BDG_DLG_X + 10, BDG_SUM_Y, BDG_DLG_W - 20, 100, 0x52AA);

    lcd.setTextColor(0x5FE0, 0x1082);
    lcd.setCursor(BDG_DLG_X + 22, BDG_SUM_Y + 12);
    lcd.printf("Tax Revenue  : +$%ld", (long)b.taxFund);

    lcd.setTextColor(0xFD20, 0x1082);
    lcd.setCursor(BDG_DLG_X + 22, BDG_SUM_Y + 32);
    lcd.printf("Total Spend  : -$%ld", (long)totalSpend);

    uint16_t cfCol = (b.cashFlow >= 0) ? 0x5FE0 : 0xF800;
    lcd.setTextColor(cfCol, 0x1082);
    lcd.setCursor(BDG_DLG_X + 22, BDG_SUM_Y + 52);
    lcd.printf("Cash Flow    : %s$%ld", (b.cashFlow >= 0) ? "+" : "-", (long)(b.cashFlow >= 0 ? b.cashFlow : -b.cashFlow));

    lcd.setTextColor(TCOL_WHITE, 0x1082);
    lcd.setCursor(BDG_DLG_X + 22, BDG_SUM_Y + 76);
    lcd.printf("Funds: $%ld   ->   Next Year: $%ld", (long)s.totalFunds, (long)projectedFunds);

    // Effectiveness summary on right side of summary box
    lcd.setTextColor(0x9CD3, 0x1082);
    lcd.setCursor(BDG_DLG_X + 290, BDG_SUM_Y + 12);
    lcd.printf("Road Eff  : %d%%", (int)((b.roadEffect * 100) / 32));
    lcd.setCursor(BDG_DLG_X + 290, BDG_SUM_Y + 32);
    lcd.printf("Fire Eff  : %d%%", (int)(b.fireEffect / 10));
    lcd.setCursor(BDG_DLG_X + 290, BDG_SUM_Y + 52);
    lcd.printf("Police Eff: %d%%", (int)(b.policeEffect / 10));

    // Footer bar
    lcd.drawFastHLine(BDG_DLG_X + 10, BDG_FTR_Y - 8, BDG_DLG_W - 20, 0x52AA);

    drawBtn(BDG_DLG_X + 10, BDG_FTR_Y, 152, 30,
            b.autoBudget ? "AUTO BUDGET: ON" : "AUTO BUDGET: OFF",
            b.autoBudget ? 0x03E0 : 0x4208, TCOL_WHITE, 0x8410);

    drawBtn(BDG_DLG_X + BDG_DLG_W - 120, BDG_FTR_Y, 110, 30,
            b.budgetPending ? "ACCEPT & GO" : "OK / CLOSE",
            0x03E0, TCOL_WHITE, TCOL_WHITE);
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
    renderHUD();
    renderToolbar();
    renderViewport();
    if (showMinimap) renderMinimap();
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
// PNG Screenshot Capture to MicroSD (Method A: LovyanGFX createPng)
// -----------------------------------------------------------------------------
static void showScreenshotBadge(const char* txt, uint16_t bg, uint16_t fg) {
    lcd.fillRect(374, 8, 28, 18, bg);
    lcd.setTextSize(1);
    lcd.setTextColor(fg, bg);
    lcd.setCursor(379, 12);
    lcd.print(txt);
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

    // Capture full 800x480 framebuffer BEFORE drawing status feedback onto HUD
    uint32_t t0 = millis();
    size_t pngLen = 0;
    uint8_t* pngData = (uint8_t*)lcd.createPng(&pngLen, 0, 0, lcd.width(), lcd.height());
    if (!pngData || pngLen == 0) {
        Serial.println("[Screenshot] lcd.createPng() failed (insufficient PSRAM/heap).");
        if (pngData) {
            //releaseCreatedPng(lcd, pngData, 0);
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
            if (chunk > 4096) chunk = 4096;
            size_t n = file.write(pngData + written, chunk);
            if (n == 0) break;
            written += n;
        }
        file.close();
        ok = (written == pngLen);
    }

    //releaseCreatedPng(lcd, pngData, 0);
    lcd.releasePngMemory();
    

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
                renderHUD();
                if (showMinimap) {
                    minimapBaseDirty = true;
                    renderMinimap(true);
                } else {
                    renderViewport();
                }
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
                bool ok = hasSDCard ? engine.saveCity(SD, "/city.cty") : engine.saveCity(LittleFS, "/city.cty");
                lcd.fillRect(618, 5, 54, 26, ok ? 0x03E0 : 0xE945);
                lcd.setTextColor(TCOL_WHITE);
                lcd.setCursor(624, 14);
                lcd.print(ok ? "SAVED" : "ERR");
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
                    lcd.fillRect(736, 5, 58, 26, 0x03E0);
                    lcd.setTextColor(TCOL_WHITE);
                    lcd.setCursor(742, 14);
                    lcd.print("UNDONE");
                    delay(150);
                    minimapBaseDirty = true;
                    renderHUD();
                    renderViewport();
                    if (showMinimap) renderMinimap(true);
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
                renderMinimap();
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
                    if (showMinimap) renderMinimap();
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
                        if (showMinimap) renderMinimap(true);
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

    // Initialize Storage
    spiSD.begin(12, 13, 11, 10); // SCK=12, MISO=13, MOSI=11, CS=10
    if (SD.begin(10, spiSD, 20000000)) {
        hasSDCard = true;
        Serial.println("[Storage] MicroSD Card Mounted");
    } else {
        LittleFS.begin(true);
        Serial.println("[Storage] LittleFS Mounted (Internal Flash)");
    }

    // Load tiles.png into Octal PSRAM
    lcd.setCursor(240, 280);
    lcd.print("Loading tiles.png...");
    bool tilesOk = tileMgr.init(lcd, hasSDCard);
    if (tilesOk) {
        Serial.println("[Tiles] tiles.png loaded successfully into PSRAM!");
    } else {
        Serial.println("[Tiles] Using procedural tile renderer fallback.");
    }

    // Load sprites.png (or /sprites/obj*-*.png) into Octal PSRAM
    lcd.setCursor(240, 300);
    lcd.print("Loading sprites.png...");
    bool spritesOk = spriteMgr.init(lcd, hasSDCard);
    if (spritesOk) {
        Serial.printf("[Sprites] Loaded %d PNG frames into PSRAM!\n", spriteMgr.getLoadedFrameCount());
    } else {
        Serial.println("[Sprites] Using procedural sprite renderer fallback.");
    }

    // Register Serial message handler & initialize Simulation Engine with hardware RNG seed
    engine.setMessageCallback(onCityMessage);
    engine.initNewCity(esp_random());

    delay(800);
    lcd.fillScreen(TCOL_BLACK);

    // Initial Full Render
    renderHUD();
    renderToolbar();
    renderViewport();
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
            if (showMinimap) renderMinimap();
        }
    } else if ((spritesMoved || blinkChanged) && !isTouching) {
        if (blinkChanged && engine.getStats().powerShortage) {
            renderHUD();
        }
        renderViewport();
        if (showMinimap) {
            renderMinimap();
        }
    }

    delay(10); // ~100 Hz touch sampling
}
