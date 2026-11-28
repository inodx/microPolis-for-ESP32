#pragma once

#include <stdint.h>
#include <LovyanGFX.hpp>
#include "micropolis_defs.h"

// =============================================================================
// Micropolis CYD 8048S043 Tile Graphics Subsystem
// High-detail 16x16 pixel retro tile procedural rendering fallback
// Fully compatible with MapTileCharacters
// =============================================================================

// 16-bit RGB565 High-Contrast Color Palette
#define TCOL_BLACK       0x0000
#define TCOL_WHITE       0xFFFF
#define TCOL_DIRT        0x2384  // Natural grassy terrain green
#define TCOL_DIRT_DARK   0x1B23
#define TCOL_WATER       0x1A7E  // Ocean / River Blue
#define TCOL_WATER_DEEP  0x11DC
#define TCOL_WATER_WAVE  0x7E3F  // Cyan specular wave
#define TCOL_TREE_DARK   0x0B21  // Pine needle dark green
#define TCOL_TREE_LIGHT  0x24C5  // Leaf highlight
#define TCOL_TREE_TRUNK  0x5A82  // Wood bark brown
#define TCOL_ROAD        0x4208  // Asphalt Gray
#define TCOL_ROAD_LINE   0xE71C  // White lane marker
#define TCOL_RAIL_WOOD   0x6283  // Wooden sleeper
#define TCOL_RAIL_STEEL  0xC618  // Shiny steel track
#define TCOL_WIRE_STEEL  0x8410  // Gray pylon
#define TCOL_WIRE_SPARK  0xFFE0  // Electric Yellow
#define TCOL_RES_ROOF    0xD225  // Terracotta house roof
#define TCOL_RES_WALL    0xF7BE  // Warm stucco wall
#define TCOL_COM_WALL    0x4DDF  // Cyan tinted office glass
#define TCOL_COM_FRAME   0x228B  // Steel facade
#define TCOL_IND_BRICK   0xD3A1  // Orange/red brick factory
#define TCOL_IND_ROOF    0x6B6D  // Corrugated metal roof
#define TCOL_COAL_DARK   0x2945  // Coal furnace graphite
#define TCOL_NUC_DOME    0xAD7F  // Concrete dome purple-gray
#define TCOL_FIRE_RED    0xE945  // Fire station bright red
#define TCOL_POLICE_BLUE 0x1A5F  // Police department navy/blue
#define TCOL_PARK_GREEN  0x3566  // Manicured lawn
#define TCOL_RUBBLE      0x3186  // Ash debris
#define TCOL_FLAME       0xFD00  // Wildfire flame

// -----------------------------------------------------------------------------
// 16x16 Procedural Tile Renderer Fallback
// -----------------------------------------------------------------------------
inline void drawTile16(LGFX_Device& gfx, int px, int py, uint16_t tileRaw) {
    uint16_t tid = tileRaw & TILE_MASK;
    bool powered = (tileRaw & PWRBIT) != 0;
    bool isZoneCtr = (tileRaw & ZONEBIT) != 0;

    // 0. Unpowered Zone Flash Indicator (LIGHTNINGBOLT = 827)
    if (tid == LIGHTNINGBOLT) {
        gfx.fillRect(px, py, 16, 16, 0x9000);       // Deep red warning background
        gfx.drawRect(px, py, 16, 16, 0xF800);       // Bright red border
        gfx.fillTriangle(px + 10, py + 1, px + 4, py + 8, px + 9, py + 8, 0xFFE0);
        gfx.fillTriangle(px + 7, py + 7, px + 12, py + 7, px + 6, py + 14, 0xFFE0);
        gfx.drawLine(px + 9, py + 3, px + 6, py + 7, TCOL_WHITE);
        gfx.drawLine(px + 9, py + 8, px + 7, py + 12, TCOL_WHITE);
        return;
    }

    // 1. Water / River / Shorelines
    if (isWater(tileRaw)) {
        gfx.fillRect(px, py, 16, 16, TCOL_WATER);
        gfx.drawFastHLine(px + 3, py + 4, 4, TCOL_WATER_WAVE);
        gfx.drawFastHLine(px + 9, py + 11, 4, TCOL_WATER_WAVE);
        gfx.drawPixel(px + 10, py + 5, TCOL_WATER_DEEP);
        gfx.drawPixel(px + 4, py + 12, TCOL_WATER_DEEP);
        return;
    }

    // 2. Trees / Forest
    if (isTree(tileRaw)) {
        gfx.fillRect(px, py, 16, 16, TCOL_DIRT);
        auto drawTree = [&](int tx, int ty) {
            gfx.fillTriangle(tx + 2, ty + 7, tx + 4, ty + 1, tx + 6, ty + 7, TCOL_TREE_DARK);
            gfx.drawFastHLine(tx + 3, ty + 4, 3, TCOL_TREE_LIGHT);
            gfx.drawFastVLine(tx + 4, ty + 8, 2, TCOL_TREE_TRUNK);
        };
        drawTree(px + 1, py + 1);
        drawTree(px + 8, py + 3);
        drawTree(px + 4, py + 7);
        return;
    }

    // Inverse mapping from canonical Micropolis land network offset (0..10)
    // to 4-bit connection mask: North(1), East(2), South(4), West(8)
    static const uint8_t kNetworkConnMask[11] = {
        10, // +0: Horizontal (E|W)
         5, // +1: Vertical (N|S)
         3, // +2: Corner NE (N|E)
         6, // +3: Corner SE (E|S)
        12, // +4: Corner SW (S|W)
         9, // +5: Corner NW (W|N)
        11, // +6: T-North (W|N|E)
         7, // +7: T-East (N|E|S)
        14, // +8: T-South (E|S|W)
        13, // +9: T-West (S|W|N)
        15  // +10: 4-way Intersection (N|E|S|W)
    };

    // 3. Roads, Bridges & Road Crossings
    if (isRoad(tileRaw)) {
        // Road bridges over water
        if (tid == HBRIDGE || tid == BRWH || (tid >= HBRDG0 && tid <= HBRDG3)) {
            gfx.fillRect(px, py, 16, 16, TCOL_WATER);
            gfx.fillRect(px, py + 4, 16, 8, TCOL_ROAD);
            gfx.drawFastHLine(px, py + 8, 16, TCOL_ROAD_LINE);
            return;
        }
        if (tid == VBRIDGE || tid == BRWV || (tid >= VBRDG0 && tid <= VBRDG3)) {
            gfx.fillRect(px, py, 16, 16, TCOL_WATER);
            gfx.fillRect(px + 4, py, 8, 16, TCOL_ROAD);
            gfx.drawFastVLine(px + 8, py, 16, TCOL_ROAD_LINE);
            return;
        }

        // Road + Powerline crossings
        if (tid == HROADPOWER || tid == VROADPOWER) {
            uint16_t wireCol = powered ? TCOL_WIRE_SPARK : TCOL_WIRE_STEEL;
            gfx.fillRect(px, py, 16, 16, TCOL_DIRT);
            if (tid == HROADPOWER) {
                gfx.fillRect(px, py + 4, 16, 8, TCOL_ROAD);
                gfx.drawFastHLine(px, py + 7, 16, TCOL_ROAD_LINE);
                gfx.drawFastVLine(px + 7, py, 16, wireCol);
            } else {
                gfx.fillRect(px + 4, py, 8, 16, TCOL_ROAD);
                gfx.drawFastVLine(px + 7, py, 16, TCOL_ROAD_LINE);
                gfx.drawFastHLine(px, py + 7, 16, wireCol);
            }
            if (powered) gfx.drawPixel(px + 7, py + 7, TCOL_WHITE);
            return;
        }

        // Road + Rail crossings
        if (tid == HRAILROAD || tid == VRAILROAD) {
            gfx.fillRect(px, py, 16, 16, TCOL_DIRT);
            if (tid == HRAILROAD) {
                // Horizontal rail + vertical road
                for (int i = 2; i < 16; i += 4) gfx.drawFastVLine(px + i, py + 3, 10, TCOL_RAIL_WOOD);
                gfx.fillRect(px + 4, py, 8, 16, TCOL_ROAD);
                gfx.drawFastHLine(px, py + 5, 16, TCOL_RAIL_STEEL);
                gfx.drawFastHLine(px, py + 10, 16, TCOL_RAIL_STEEL);
            } else {
                // Vertical rail + horizontal road
                for (int i = 2; i < 16; i += 4) gfx.drawFastHLine(px + 3, py + i, 10, TCOL_RAIL_WOOD);
                gfx.fillRect(px, py + 4, 16, 8, TCOL_ROAD);
                gfx.drawFastVLine(px + 5, py, 16, TCOL_RAIL_STEEL);
                gfx.drawFastVLine(px + 10, py, 16, TCOL_RAIL_STEEL);
            }
            return;
        }

        gfx.fillRect(px, py, 16, 16, TCOL_DIRT);
        uint16_t normTid = tid;
        uint8_t trafLevel = 0; // 0: none, 1: low, 2: high
        uint8_t trafFrame = 0;
        if (normTid >= LTRFBASE && normTid <= LASTROAD && normTid != BRWV) {
            uint16_t off = (normTid - ROADBASE) & 15;
            if (off >= 2 && off <= 12) {
                if (normTid < HTRFBASE) {
                    trafLevel = 1;
                    trafFrame = (uint8_t)((normTid - LTRFBASE) >> 4) & 3;
                } else {
                    trafLevel = 2;
                    trafFrame = (uint8_t)((normTid - HTRFBASE) >> 4) & 3;
                }
                normTid = ROADBASE + off;
            }
        }
        uint8_t conn = (normTid >= ROADS && normTid <= INTERSECTION) ? kNetworkConnMask[normTid - ROADS] : 10;

        // Central hub
        gfx.fillRect(px + 4, py + 4, 8, 8, TCOL_ROAD);

        // Connections: North(1), East(2), South(4), West(8)
        if (conn & 1) gfx.fillRect(px + 4, py, 8, 4, TCOL_ROAD);
        if (conn & 2) gfx.fillRect(px + 12, py + 4, 4, 8, TCOL_ROAD);
        if (conn & 4) gfx.fillRect(px + 4, py + 12, 8, 4, TCOL_ROAD);
        if (conn & 8) gfx.fillRect(px, py + 4, 4, 8, TCOL_ROAD);

        // Dashed lane lines
        if ((conn & 5) == 5 && !(conn & 10)) {
            // Straight vertical
            gfx.fillRect(px + 7, py + 2, 2, 4, TCOL_ROAD_LINE);
            gfx.fillRect(px + 7, py + 10, 2, 4, TCOL_ROAD_LINE);
            if (trafLevel >= 1) {
                int cy = 1 + (trafFrame * 3);
                gfx.fillRect(px + 5, py + cy, 2, 3, 0xFFE0);
                if (trafLevel >= 2) {
                    int cy2 = 12 - (trafFrame * 3);
                    gfx.fillRect(px + 9, py + cy2, 2, 3, 0xF800);
                }
            }
        } else if ((conn & 10) == 10 && !(conn & 5)) {
            // Straight horizontal
            gfx.fillRect(px + 2, py + 7, 4, 2, TCOL_ROAD_LINE);
            gfx.fillRect(px + 10, py + 7, 4, 2, TCOL_ROAD_LINE);
            if (trafLevel >= 1) {
                int cx = 1 + (trafFrame * 3);
                gfx.fillRect(px + cx, py + 5, 3, 2, 0xFFE0);
                if (trafLevel >= 2) {
                    int cx2 = 12 - (trafFrame * 3);
                    gfx.fillRect(px + cx2, py + 9, 3, 2, 0xF800);
                }
            }
        } else {
            gfx.drawPixel(px + 7, py + 7, TCOL_ROAD_LINE);
            if (trafLevel >= 1) {
                int ox = 5 + ((trafFrame & 1) * 4);
                int oy = 5 + (((trafFrame >> 1) & 1) * 4);
                gfx.fillRect(px + ox, py + oy, 2, 2, (trafLevel >= 2) ? 0xF800 : 0xFFE0);
            }
        }
        return;
    }

    // 4. Power Lines (including water wires & rail+wire crossings)
    if (isWire(tileRaw)) {
        uint16_t wireCol = powered ? TCOL_WIRE_SPARK : TCOL_WIRE_STEEL;

        // Power lines over water
        if (tid == HPOWER || tid == VPOWER) {
            gfx.fillRect(px, py, 16, 16, TCOL_WATER);
            gfx.drawRect(px + 5, py + 5, 6, 6, TCOL_WIRE_STEEL);
            if (tid == HPOWER) gfx.drawFastHLine(px, py + 7, 16, wireCol);
            else               gfx.drawFastVLine(px + 7, py, 16, wireCol);
            if (powered) gfx.drawPixel(px + 7, py + 7, TCOL_WHITE);
            return;
        }

        // Rail + Powerline crossings
        if (tid == RAILHPOWERV || tid == RAILVPOWERH) {
            gfx.fillRect(px, py, 16, 16, TCOL_DIRT);
            if (tid == RAILHPOWERV) {
                for (int i = 2; i < 16; i += 4) gfx.drawFastVLine(px + i, py + 2, 12, TCOL_RAIL_WOOD);
                gfx.drawFastHLine(px, py + 5, 16, TCOL_RAIL_STEEL);
                gfx.drawFastHLine(px, py + 10, 16, TCOL_RAIL_STEEL);
                gfx.drawFastVLine(px + 7, py, 16, wireCol);
            } else {
                for (int i = 2; i < 16; i += 4) gfx.drawFastHLine(px + 2, py + i, 12, TCOL_RAIL_WOOD);
                gfx.drawFastVLine(px + 5, py, 16, TCOL_RAIL_STEEL);
                gfx.drawFastVLine(px + 10, py, 16, TCOL_RAIL_STEEL);
                gfx.drawFastHLine(px, py + 7, 16, wireCol);
            }
            if (powered) gfx.drawPixel(px + 7, py + 7, TCOL_WHITE);
            return;
        }

        gfx.fillRect(px, py, 16, 16, TCOL_DIRT);
        uint8_t conn = (tid >= LHPOWER && tid <= LVPOWER10) ? kNetworkConnMask[tid - LHPOWER] : 10;

        // Pylon central post
        gfx.drawRect(px + 5, py + 5, 6, 6, TCOL_WIRE_STEEL);
        if (conn & 1) gfx.drawFastVLine(px + 7, py, 6, wireCol);
        if (conn & 2) gfx.drawFastHLine(px + 10, py + 7, 6, wireCol);
        if (conn & 4) gfx.drawFastVLine(px + 7, py + 10, 6, wireCol);
        if (conn & 8) gfx.drawFastHLine(px, py + 7, 6, wireCol);

        if (powered) {
            gfx.drawPixel(px + 7, py + 7, TCOL_WHITE);
        }
        return;
    }

    // 5. Railroads & Rail Bridges
    if (isRail(tileRaw)) {
        if (tid == HRAIL || tid == VRAIL) {
            gfx.fillRect(px, py, 16, 16, TCOL_WATER);
            if (tid == HRAIL) {
                for (int i = 2; i < 16; i += 4) gfx.drawFastVLine(px + i, py + 2, 12, TCOL_RAIL_WOOD);
                gfx.drawFastHLine(px, py + 5, 16, TCOL_RAIL_STEEL);
                gfx.drawFastHLine(px, py + 10, 16, TCOL_RAIL_STEEL);
            } else {
                for (int i = 2; i < 16; i += 4) gfx.drawFastHLine(px + 2, py + i, 12, TCOL_RAIL_WOOD);
                gfx.drawFastVLine(px + 5, py, 16, TCOL_RAIL_STEEL);
                gfx.drawFastVLine(px + 10, py, 16, TCOL_RAIL_STEEL);
            }
            return;
        }

        gfx.fillRect(px, py, 16, 16, TCOL_DIRT);
        uint8_t conn = (tid >= LHRAIL && tid <= LVRAIL10) ? kNetworkConnMask[tid - LHRAIL] : 10;

        if ((conn & 5) == 5 && !(conn & 10)) {
            // Straight vertical
            for (int i = 2; i < 16; i += 4) gfx.drawFastHLine(px + 2, py + i, 12, TCOL_RAIL_WOOD);
            gfx.drawFastVLine(px + 5, py, 16, TCOL_RAIL_STEEL);
            gfx.drawFastVLine(px + 10, py, 16, TCOL_RAIL_STEEL);
        } else if ((conn & 10) == 10 && !(conn & 5)) {
            // Straight horizontal
            for (int i = 2; i < 16; i += 4) gfx.drawFastVLine(px + i, py + 2, 12, TCOL_RAIL_WOOD);
            gfx.drawFastHLine(px, py + 5, 16, TCOL_RAIL_STEEL);
            gfx.drawFastHLine(px, py + 10, 16, TCOL_RAIL_STEEL);
        } else {
            // Turn or junction
            gfx.fillRect(px + 4, py + 4, 8, 8, TCOL_RAIL_WOOD);
            if (conn & 1) { gfx.drawFastVLine(px + 5, py, 6, TCOL_RAIL_STEEL); gfx.drawFastVLine(px + 10, py, 6, TCOL_RAIL_STEEL); }
            if (conn & 2) { gfx.drawFastHLine(px + 10, py + 5, 6, TCOL_RAIL_STEEL); gfx.drawFastHLine(px + 10, py + 10, 6, TCOL_RAIL_STEEL); }
            if (conn & 4) { gfx.drawFastVLine(px + 5, py + 10, 6, TCOL_RAIL_STEEL); gfx.drawFastVLine(px + 10, py + 10, 6, TCOL_RAIL_STEEL); }
            if (conn & 8) { gfx.drawFastHLine(px, py + 5, 6, TCOL_RAIL_STEEL); gfx.drawFastHLine(px, py + 10, 6, TCOL_RAIL_STEEL); }
            gfx.drawRect(px + 5, py + 5, 6, 6, TCOL_RAIL_STEEL);
        }
        return;
    }

    // 6. Residential Zones (Vacant + 12 Houses + 16 Apartments + Hospital + Church)
    if (isResidential(tileRaw)) {
        gfx.fillRect(px, py, 16, 16, TCOL_DIRT);
        if (tid < RESBASE + 9) {
            // Vacant 3x3 plot (240..248)
            gfx.drawRect(px + 1, py + 1, 14, 14, TCOL_RES_ROOF);
        } else if (tid >= LHTHR && tid <= HHTHR) {
            // Single-family detached houses (249..260: 4 land-value classes x 3 styles)
            int hIdx = tid - LHTHR;
            int valClass = hIdx / 3; // 0..3
            int style = hIdx % 3;    // 0..2
            static const uint16_t kHouseWall[4] = { 0xC618, TCOL_RES_WALL, 0xFFBC, 0xFFFF };
            static const uint16_t kHouseRoof[4] = { 0x7308, TCOL_RES_ROOF, 0x24A6, 0x2A78 };
            uint16_t wallCol = kHouseWall[valClass];
            uint16_t roofCol = kHouseRoof[valClass];

            int bodyW = 9 + (style == 2 ? 2 : 0);
            int bodyX = px + (16 - bodyW) / 2;
            gfx.fillRect(bodyX, py + 7, bodyW, 7, wallCol);
            gfx.fillTriangle(bodyX - 2, py + 7, px + 8, py + 2 + (style == 1 ? 1 : 0),
                             bodyX + bodyW + 1, py + 7, roofCol);
            gfx.fillRect(bodyX + 2, py + 10, 2, 4, 0x4208); // Door
            gfx.fillRect(bodyX + bodyW - 4, py + 9, 2, 2, 0x9E7F); // Window
            if (valClass >= 2) {
                gfx.drawPixel(px + 2, py + 13, 0x2544); // Garden bush
            }
        } else if (tid >= HOSPITALBASE && tid < CHURCHBASE) {
            // Hospital (405..413): White clinic with red cross
            gfx.fillRect(px + 1, py + 1, 14, 14, TCOL_WHITE);
            gfx.drawRect(px + 1, py + 1, 14, 14, 0xB596);
            gfx.fillRect(px + 6, py + 3, 4, 10, 0xF800);
            gfx.fillRect(px + 3, py + 6, 10, 4, 0xF800);
        } else if (tid >= CHURCHBASE && tid <= LASTRES) {
            // Church (414..422): Stone chapel with steeple cross
            gfx.fillRect(px + 3, py + 6, 10, 9, 0xCE59);
            gfx.fillTriangle(px + 2, py + 6, px + 8, py + 1, px + 14, py + 6, 0x528A);
            gfx.drawFastVLine(px + 8, py + 1, 5, 0xFEA0);
            gfx.drawFastHLine(px + 6, py + 3, 5, 0xFEA0);
            gfx.fillRect(px + 7, py + 11, 2, 4, 0x4208);
        } else {
            // 3x3 Residential Apartments (261..404: 4 land-value classes x 4 densities)
            int aIdx = (tid - (RZB - 4)) / 9; // 0..15
            if (aIdx < 0) aIdx = 0;
            if (aIdx > 15) aIdx = 15;
            int valClass = aIdx / 4; // 0..3
            int den = aIdx % 4;      // 0..3

            static const uint16_t kAptWall[4]   = { 0x8C51, 0x73AE, 0x5BDF, 0xDF1B };
            static const uint16_t kAptBorder[4] = { 0x4A49, 0x39E7, 0x294B, 0x9C92 };
            uint16_t wallCol   = kAptWall[valClass];
            uint16_t borderCol = kAptBorder[valClass];

            int topY = 5 - den;              // 5, 4, 3, 2
            int h    = 9 + den + (den > 1 ? 1 : 0);
            if (topY + h > 15) h = 15 - topY;
            gfx.fillRect(px + 2, py + topY, 12, h, wallCol);
            gfx.drawRect(px + 2, py + topY, 12, h, borderCol);
            if (den >= 2) {
                gfx.drawFastHLine(px + 3, py + topY + 1, 10, (valClass == 3) ? 0xFEA0 : 0xBDF7);
            }
            for (int r = topY + 3; r <= topY + h - 3; r += 3) {
                for (int c = 4; c <= 10; c += 3) {
                    gfx.drawPixel(px + c, py + r, TCOL_WHITE);
                }
            }
        }
        return;
    }

    // 7. Commercial Zones (4 land-value classes x 5 densities = 20 variants + vacant)
    if (isCommercial(tileRaw)) {
        gfx.fillRect(px, py, 16, 16, TCOL_DIRT);
        if (tid < COMBASE + 9) {
            gfx.drawRect(px + 1, py + 1, 14, 14, TCOL_COM_WALL);
        } else {
            int idx = (tid - (COMBASE + 9)) / 9; // 0..19
            if (idx > 19) idx = 19;
            int valClass = idx / 5;              // 0..3 (land value class)
            int den = idx % 5;                   // 0..4 (density 1..5)

            static const uint16_t kComWall[4]   = { 0x5AEB, 0x4A99, TCOL_COM_WALL, 0x7F3F };
            static const uint16_t kComFrame[4]  = { 0x3186, 0x294B, TCOL_COM_FRAME, 0xFEA0 };
            static const uint16_t kComAwning[4] = { 0xA186, 0xD800, 0xF800, 0xFEA0 };
            uint16_t wallCol   = kComWall[valClass];
            uint16_t frameCol  = kComFrame[valClass];
            uint16_t awningCol = kComAwning[valClass];

            if (den == 0) {
                // Density 1: Small corner shop
                gfx.fillRect(px + 3, py + 7, 10, 7, frameCol);
                gfx.drawFastHLine(px + 3, py + 7, 10, awningCol);
                gfx.fillRect(px + 5, py + 9, 3, 3, wallCol);
                gfx.fillRect(px + 10, py + 10, 2, 4, 0x4208);
            } else if (den == 1) {
                // Density 2: Larger retail storefront
                gfx.fillRect(px + 2, py + 5, 12, 9, frameCol);
                gfx.drawFastHLine(px + 2, py + 5, 12, awningCol);
                gfx.fillRect(px + 4, py + 8, 4, 4, wallCol);
                gfx.fillRect(px + 10, py + 8, 2, 6, 0x4208);
            } else if (den == 2) {
                // Density 3: Mid-rise office block
                gfx.fillRect(px + 2, py + 3, 12, 11, wallCol);
                gfx.drawRect(px + 2, py + 3, 12, 11, frameCol);
                gfx.drawFastHLine(px + 3, py + 6, 10, TCOL_WHITE);
                gfx.drawFastHLine(px + 3, py + 10, 10, TCOL_WHITE);
            } else if (den == 3) {
                // Density 4: High-rise glass tower
                gfx.fillRect(px + 2, py + 1, 12, 14, wallCol);
                gfx.drawRect(px + 2, py + 1, 12, 14, frameCol);
                for (int y = 3; y <= 12; y += 3) {
                    gfx.drawFastHLine(px + 3, py + y, 10, TCOL_WHITE);
                }
            } else {
                // Density 5: Skyscraper with crown trim
                gfx.fillRect(px + 1, py + 1, 14, 14, wallCol);
                gfx.drawRect(px + 1, py + 1, 14, 14, frameCol);
                gfx.drawFastHLine(px + 3, py + 1, 10, (valClass == 3) ? 0xFEA0 : TCOL_WHITE);
                for (int y = 3; y <= 12; y += 2) {
                    gfx.drawFastHLine(px + 3, py + y, 10, TCOL_WHITE);
                }
                gfx.drawFastVLine(px + 8, py + 2, 12, frameCol);
            }
        }
        return;
    }

    // 8. Industrial Zones (4 densities x 2 styles = 8 variants + vacant)
    if (isIndustrial(tileRaw)) {
        gfx.fillRect(px, py, 16, 16, TCOL_DIRT);
        if (tid < INDBASE + 9) {
            gfx.drawRect(px + 1, py + 1, 14, 14, TCOL_IND_BRICK);
        } else {
            int variant = (tid - (INDBASE + 9)) / 9; // 0..7
            int den = variant & 3;                   // 0..3
            bool altStyle = (variant >= 4);
            uint16_t wallCol = altStyle ? 0xB300 : TCOL_IND_BRICK;
            uint16_t roofCol = (den >= 2) ? TCOL_IND_ROOF : 0x528A;
            gfx.fillRect(px + 2, py + 5 - (den > 1 ? 2 : 0), 12, 9 + (den > 1 ? 2 : 0), wallCol);
            gfx.fillRect(px + 2, py + 5 - (den > 1 ? 2 : 0), 12, 3, roofCol);
            gfx.fillRect(px + 9, py + 2, 3, 5, TCOL_COAL_DARK);
            if (den >= 3) {
                gfx.fillRect(px + 4, py + 1, 2, 5, TCOL_COAL_DARK); // Heavy plant twin stack
            }
            gfx.fillRect(px + 4, py + 9, 4, 5, 0x2104);
        }
        return;
    }

    // 9. Special Facilities & Power Plants (canonical *BASE ranges)
    if (tid >= COALBASE && tid < COALBASE + 16) {
        gfx.fillRect(px, py, 16, 16, TCOL_COAL_DARK);
        if (isZoneCtr) {
            gfx.fillRect(px + 3, py + 3, 10, 10, 0x4A49);
            gfx.drawPixel(px + 5, py + 5, 0xFBE0);
            gfx.drawPixel(px + 6, py + 5, 0xFBE0);
        }
        return;
    }
    if (tid >= NUCLEARBASE && tid < NUCLEARBASE + 16) {
        gfx.fillRect(px, py, 16, 16, TCOL_NUC_DOME);
        if (isZoneCtr) {
            gfx.fillCircle(px + 8, py + 8, 5, TCOL_WHITE);
            gfx.drawCircle(px + 8, py + 8, 5, 0x4208);
        }
        return;
    }
    if (tid >= FIRESTBASE && tid < FIRESTBASE + 9) {
        gfx.fillRect(px, py, 16, 16, TCOL_FIRE_RED);
        if (isZoneCtr) {
            gfx.fillRect(px + 3, py + 7, 10, 7, TCOL_WHITE);
            gfx.drawFastHLine(px + 3, py + 9, 10, 0x8410);
        }
        return;
    }
    if (tid >= POLICESTBASE && tid < POLICESTBASE + 9) {
        gfx.fillRect(px, py, 16, 16, TCOL_POLICE_BLUE);
        if (isZoneCtr) {
            gfx.fillRect(px + 4, py + 4, 8, 8, TCOL_WHITE);
            gfx.fillRect(px + 6, py + 6, 4, 4, 0xFD20);
        }
        return;
    }
    if (tid >= STADIUMBASE && tid < FULLSTADIUMBASE + 16) {
        gfx.fillRect(px, py, 16, 16, 0x2423);
        if (isZoneCtr) {
            gfx.fillRect(px + 2, py + 4, 12, 8, 0x1D63); // Grass field
            gfx.drawRect(px + 2, py + 4, 12, 8, TCOL_WHITE);
        }
        return;
    }
    if (tid >= PORTBASE && tid < PORTBASE + 16) {
        gfx.fillRect(px, py, 16, 16, TCOL_WATER_DEEP);
        gfx.fillRect(px + 2, py + 2, 12, 12, 0x6325); // Pier wood
        return;
    }
    if (tid >= AIRPORTBASE && tid < AIRPORTBASE + 36) {
        gfx.fillRect(px, py, 16, 16, TCOL_ROAD);
        if (isZoneCtr) {
            gfx.drawFastHLine(px, py + 8, 16, TCOL_WHITE); // Runway strip
        }
        return;
    }
    if (isPark(tileRaw)) {
        gfx.fillRect(px, py, 16, 16, TCOL_PARK_GREEN);
        if (tid >= FOUNTAIN && tid <= FOUNTAIN + 3) {
            // Animated 4-frame stone park fountain
            int f = (tid - FOUNTAIN) & 3;
            gfx.drawRect(px + 2, py + 2, 12, 12, 0xC618);       // Stone plaza edge
            gfx.fillCircle(px + 8, py + 8, 5, TCOL_WATER);      // Basin water
            gfx.drawCircle(px + 8, py + 8, 5, 0xE71C);          // Stone basin rim
            int r = 1 + (f & 3);
            gfx.drawCircle(px + 8, py + 8, r, TCOL_WATER_WAVE); // Expanding ripple
            gfx.fillCircle(px + 8, py + 8, 1 + (f & 1), TCOL_WHITE); // Center spray
            if (f & 1) {
                gfx.drawPixel(px + 6, py + 6, TCOL_WHITE);
                gfx.drawPixel(px + 10, py + 10, TCOL_WHITE);
            } else {
                gfx.drawPixel(px + 10, py + 6, TCOL_WHITE);
                gfx.drawPixel(px + 6, py + 10, TCOL_WHITE);
            }
        } else {
            // Distinct procedural variants for WOODS2..WOODS5 (40..43)
            int variant = (tid >= WOODS2 && tid <= WOODS5) ? (tid - WOODS2) : 0;
            auto drawParkTree = [&](int tx, int ty) {
                gfx.fillTriangle(tx + 1, ty + 6, tx + 3, ty + 1, tx + 5, ty + 6, TCOL_TREE_DARK);
                gfx.drawFastHLine(tx + 2, ty + 4, 3, TCOL_TREE_LIGHT);
                gfx.drawFastVLine(tx + 3, ty + 7, 2, TCOL_TREE_TRUNK);
            };
            switch (variant) {
                case 0: // WOODS2: Lawn with single centerpiece tree and flower border
                    gfx.drawRect(px + 1, py + 1, 14, 14, 0x4E68);
                    drawParkTree(px + 5, py + 3);
                    gfx.drawPixel(px + 3, py + 12, 0xFFE0);
                    gfx.drawPixel(px + 12, py + 12, 0xF81F);
                    break;
                case 1: // WOODS3: Twin trees with diagonal garden path
                    gfx.drawFastHLine(px + 2, py + 8, 12, 0xCE59);
                    drawParkTree(px + 2, py + 1);
                    drawParkTree(px + 9, py + 6);
                    gfx.drawPixel(px + 4, py + 12, 0xFD20);
                    break;
                case 2: // WOODS4: Cross walkway with corner shrubs and flowers
                    gfx.fillRect(px + 7, py, 2, 16, 0xCE59);
                    gfx.fillRect(px, py + 7, 16, 2, 0xCE59);
                    gfx.fillCircle(px + 3, py + 3, 2, TCOL_TREE_DARK);
                    gfx.fillCircle(px + 12, py + 12, 2, TCOL_TREE_DARK);
                    gfx.drawPixel(px + 12, py + 3, 0xF800);
                    gfx.drawPixel(px + 3, py + 12, 0xFFE0);
                    break;
                default: // WOODS5: Lush 3-tree park grove
                    drawParkTree(px + 1, py + 1);
                    drawParkTree(px + 9, py + 2);
                    drawParkTree(px + 5, py + 7);
                    gfx.drawPixel(px + 2, py + 13, 0xFFE0);
                    gfx.drawPixel(px + 13, py + 12, 0xF800);
                    break;
            }
        }
        return;
    }

    // 10. Animated Special Tiles (Radar, Coal Smoke, Football Game, Nuclear Swirl)
    if (tid >= RADAR0 && tid <= LASTRADAR) {
        gfx.fillRect(px, py, 16, 16, TCOL_ROAD);
        gfx.drawCircle(px + 8, py + 8, 5, TCOL_WHITE);
        static const int8_t rdx[8] = { 0, 3, 4, 3, 0, -3, -4, -3 };
        static const int8_t rdy[8] = { -4, -3, 0, 3, 4, 3, 0, -3 };
        int f = (tid - RADAR0) & 7;
        gfx.fillRect(px + 7 + rdx[f], py + 7 + rdy[f], 2, 2, 0x07E0);
        return;
    }
    if (isIndSmoke(tileRaw)) {
        // Animated industrial factory smokestack (852..859, 884..915)
        gfx.fillRect(px, py, 16, 16, TCOL_DIRT);
        gfx.fillRect(px + 2, py + 6, 12, 8, TCOL_IND_BRICK);
        gfx.fillRect(px + 9, py + 4, 3, 6, TCOL_COAL_DARK);
        int f = (tid - SMOKEBASE) & 3;
        gfx.fillCircle(px + 9 + f, py + 4 - (f >> 1), 2 + (f & 1), 0xAD55);
        gfx.drawPixel(px + 10 + f, py + 3 - (f >> 1), TCOL_WHITE);
        return;
    }
    if (tid >= COALSMOKE1 && tid <= LASTCOALSMOKE) {
        gfx.fillRect(px, py, 16, 16, TCOL_COAL_DARK);
        int f = (tid - COALSMOKE1) & 3;
        gfx.fillCircle(px + 6 + f, py + 11 - (f * 2), 3, 0xAD55);
        gfx.drawPixel(px + 7 + f, py + 10 - (f * 2), TCOL_WHITE);
        return;
    }
    if (tid >= FOOTBALLGAME1 && tid <= LASTFOOTBALL) {
        gfx.fillRect(px, py, 16, 16, 0x1D63);
        gfx.drawRect(px + 1, py + 1, 14, 14, TCOL_WHITE);
        int f = (tid - FOOTBALLGAME1) & 7;
        gfx.fillRect(px + 3 + (f & 3) * 2, py + 5 + ((f >> 2) * 4), 2, 2, 0xFFE0);
        gfx.fillRect(px + 11 - (f & 3) * 2, py + 9 - ((f >> 2) * 3), 2, 2, TCOL_FIRE_RED);
        return;
    }
    if (tid >= NUKESWIRL1 && tid <= LASTNUKESWIRL) {
        gfx.fillRect(px, py, 16, 16, TCOL_NUC_DOME);
        int f = (tid - NUKESWIRL1) & 3;
        gfx.drawCircle(px + 8, py + 8, 2 + f, TCOL_WHITE);
        return;
    }

    // 11. Rubble & Fire
    if (tid >= RUBBLE && tid <= LASTRUBBLE) {
        gfx.fillRect(px, py, 16, 16, TCOL_RUBBLE);
        gfx.drawFastHLine(px + 3, py + 5, 5, 0x0000);
        gfx.drawFastHLine(px + 7, py + 10, 6, 0x0000);
        return;
    }
    if (tid >= FIREBASE && tid <= LASTFIRE) {
        int f = (tid - FIREBASE) & 3;
        gfx.fillRect(px, py, 16, 16, TCOL_FLAME);
        gfx.fillTriangle(px + 3, py + 14, px + 6 + f, py + 2 + (f & 1), px + 13, py + 14, 0xFBE0);
        gfx.drawPixel(px + 6 + f, py + 5, TCOL_WHITE);
        return;
    }

    // Default: Grassy Dirt
    gfx.fillRect(px, py, 16, 16, TCOL_DIRT);
    gfx.drawPixel(px + 3, py + 5, TCOL_DIRT_DARK);
    gfx.drawPixel(px + 11, py + 12, TCOL_DIRT_DARK);
}
