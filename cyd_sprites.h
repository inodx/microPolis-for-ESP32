#pragma once

#include <stdint.h>
#include <LovyanGFX.hpp>
#include "micropolis_defs.h"
#include "cyd_tiles.h"

// =============================================================================
// Micropolis CYD 8048S043 Procedural Sprite Renderer
// Renders all 8 canonical Micropolis dynamic sprites directly via LovyanGFX:
//   1. SPRITE_TRAIN      (32x32, 5 frames)
//   2. SPRITE_HELICOPTER (32x32, 8 directions + spinning rotor)
//   3. SPRITE_AIRPLANE   (48x48, 8 directions + takeoff bank + drop shadow)
//   4. SPRITE_SHIP       (48x48, 8 directions + animated wake)
//   5. SPRITE_MONSTER    (48x48, 4 directions x walk/roar frames + flame breath)
//   6. SPRITE_TORNADO    (48x48, 3-frame swirling funnel + debris)
//   7. SPRITE_EXPLOSION  (48x48, 6-frame blast & smoke sequence)
//   8. SPRITE_BUS        (32x32, 5 frames)
// =============================================================================

// Sprite-specific RGB565 Palette
#define SCOL_SHADOW      0x1082  // Dark ground shadow
#define SCOL_TRAIN_BODY  0x2945  // Dark steel blue-gray locomotive
#define SCOL_TRAIN_ROOF  0xAD55  // Brushed silver roof
#define SCOL_TRAIN_RED   0xD8A2  // Caboose / nose stripe red
#define SCOL_BUS_YELLOW  0xFEA0  // Transit bus bright yellow
#define SCOL_BUS_GLASS   0x5EFF  // Cyan windshield
#define SCOL_PLANE_BODY  0xF7BE  // Jetliner white-silver
#define SCOL_PLANE_WING  0xCE79  // Metallic light gray wing
#define SCOL_PLANE_TRIM  0xE882  // Airline crimson stripe
#define SCOL_COPTER_RED  0xE124  // News/rescue helicopter red
#define SCOL_SHIP_HULL   0xB183  // Cargo freighter rust red
#define SCOL_SHIP_DECK   0xE71C  // White superstructure
#define SCOL_KAIJU_DARK  0x13A2  // Monster deep forest green
#define SCOL_KAIJU_SKIN  0x25E5  // Monster bright emerald scales
#define SCOL_KAIJU_BELLY 0x9EE7  // Pale green belly
#define SCOL_KAIJU_SPIKE 0xFFE0  // Yellow dorsal spikes
#define SCOL_TORNADO_DK  0x4A49  // Storm dark gray
#define SCOL_TORNADO_LT  0x9CD3  // Swirling mist light gray
#define SCOL_BLAST_CORE  0xFFFF  // Explosion white-hot center
#define SCOL_BLAST_YEL   0xFFE0  // Explosion yellow
#define SCOL_BLAST_ORG   0xFD20  // Explosion orange
#define SCOL_BLAST_RED   0xE880  // Explosion crimson
#define SCOL_SMOKE_DK    0x528A  // Smoke dark gray
#define SCOL_SMOKE_LT    0x8410  // Smoke light gray

// Helper: 8-direction scaled vector (index 1..8: N, NE, E, SE, S, SW, W, NW)
// Magnitude ~= 100 for clean integer rotation math
static inline void spriteDir8Vec(uint8_t dir8, int& fx, int& fy) {
    static const int8_t vx[9] = {  0,    0,  71, 100,  71,   0, -71, -100, -71 };
    static const int8_t vy[9] = {  0, -100, -71,   0,  71, 100,  71,    0, -71 };
    uint8_t idx = (dir8 >= 1 && dir8 <= 8) ? dir8 : 3;
    fx = vx[idx];
    fy = vy[idx];
}

// -----------------------------------------------------------------------------
// 1. Train (32x32, frames 1..5)
// -----------------------------------------------------------------------------
inline void drawTrainSprite(LGFX_Device& gfx, int cx, int cy, const SimSprite& s) {
    if (s.frame == 5) return; // Hidden in tunnel/underpass

    if (s.frame == 1) {
        // Vertical train (N-S, 2 cars)
        gfx.fillRect(cx - 4, cy - 13, 8, 12, SCOL_TRAIN_BODY);
        gfx.drawRect(cx - 4, cy - 13, 8, 12, SCOL_TRAIN_ROOF);
        gfx.fillRect(cx - 2, cy - 11, 4, 8, SCOL_TRAIN_ROOF);
        gfx.fillRect(cx - 3, cy - 14, 6, 2, SCOL_TRAIN_RED);

        gfx.fillRect(cx - 4, cy + 1, 8, 12, SCOL_TRAIN_BODY);
        gfx.drawRect(cx - 4, cy + 1, 8, 12, SCOL_TRAIN_ROOF);
        gfx.fillRect(cx - 2, cy + 3, 4, 8, SCOL_TRAIN_ROOF);
        // Windows / Headlight
        gfx.drawPixel(cx - 3, cy - 9, 0xFFE0);
        gfx.drawPixel(cx + 2, cy - 9, 0xFFE0);
        gfx.drawPixel(cx - 3, cy + 5, 0xFFE0);
        gfx.drawPixel(cx + 2, cy + 5, 0xFFE0);
        int hy = (s.dir == 0) ? (cy - 14) : (cy + 13);
        gfx.fillRect(cx - 1, hy, 3, 2, 0xFFE0);
    } else if (s.frame == 2) {
        // Horizontal train (E-W, 2 cars)
        gfx.fillRect(cx - 13, cy - 4, 12, 8, SCOL_TRAIN_BODY);
        gfx.drawRect(cx - 13, cy - 4, 12, 8, SCOL_TRAIN_ROOF);
        gfx.fillRect(cx - 11, cy - 2, 8, 4, SCOL_TRAIN_ROOF);
        gfx.fillRect(cx - 14, cy - 3, 2, 6, SCOL_TRAIN_RED);

        gfx.fillRect(cx + 1, cy - 4, 12, 8, SCOL_TRAIN_BODY);
        gfx.drawRect(cx + 1, cy - 4, 12, 8, SCOL_TRAIN_ROOF);
        gfx.fillRect(cx + 3, cy - 2, 8, 4, SCOL_TRAIN_ROOF);
        gfx.drawPixel(cx - 9, cy - 3, 0xFFE0);
        gfx.drawPixel(cx + 5, cy - 3, 0xFFE0);
        int hx = (s.dir == 1) ? (cx + 13) : (cx - 14);
        gfx.fillRect(hx, cy - 1, 2, 3, 0xFFE0);
    } else {
        // Diagonal turning train (3: '/', 4: '\')
        int sign = (s.frame == 3) ? -1 : 1;
        for (int i = -10; i <= 10; i += 4) {
            int px = cx + i;
            int py = cy + sign * i;
            gfx.fillRect(px - 3, py - 3, 7, 7, SCOL_TRAIN_BODY);
            gfx.fillRect(px - 1, py - 1, 3, 3, SCOL_TRAIN_ROOF);
        }
        gfx.fillRect(cx + 9, cy + sign * 9, 3, 3, SCOL_TRAIN_RED);
    }
}

// -----------------------------------------------------------------------------
// 8. Bus (32x32, frames 1..5)
// -----------------------------------------------------------------------------
inline void drawBusSprite(LGFX_Device& gfx, int cx, int cy, const SimSprite& s) {
    if (s.frame == 5) return;

    if (s.frame == 1) {
        // Vertical yellow city bus
        gfx.fillRect(cx - 3, cy - 7, 7, 14, SCOL_BUS_YELLOW);
        gfx.drawRect(cx - 3, cy - 7, 7, 14, 0x8260);
        int wy = (s.dir == 0) ? (cy - 6) : (cy + 4);
        gfx.fillRect(cx - 2, wy, 5, 2, SCOL_BUS_GLASS);
        gfx.drawFastVLine(cx, cy - 3, 6, 0xFFFF);
    } else if (s.frame == 2) {
        // Horizontal yellow city bus
        gfx.fillRect(cx - 7, cy - 3, 14, 7, SCOL_BUS_YELLOW);
        gfx.drawRect(cx - 7, cy - 3, 14, 7, 0x8260);
        int wx = (s.dir == 1) ? (cx + 4) : (cx - 6);
        gfx.fillRect(wx, cy - 2, 2, 5, SCOL_BUS_GLASS);
        gfx.drawFastHLine(cx - 3, cy, 6, 0xFFFF);
    } else {
        // Diagonal turn
        int sign = (s.frame == 3) ? -1 : 1;
        for (int i = -4; i <= 4; i += 2) {
            gfx.fillRect(cx + i - 2, cy + sign * i - 2, 5, 5, SCOL_BUS_YELLOW);
        }
        gfx.fillRect(cx + 3, cy + sign * 3, 2, 2, SCOL_BUS_GLASS);
    }
}

// -----------------------------------------------------------------------------
// 2. Helicopter (32x32, 8 directions + spinning main rotor)
// -----------------------------------------------------------------------------
inline void drawCopterSprite(LGFX_Device& gfx, int cx, int cy, const SimSprite& s) {
    int fx, fy;
    spriteDir8Vec(s.frame, fx, fy);

    // Ground drop shadow
    gfx.fillCircle(cx + 4, cy + 5, 4, SCOL_SHADOW);

    // Tail boom extending backward
    int tailX = cx - (fx * 11) / 100;
    int tailY = cy - (fy * 11) / 100;
    gfx.drawLine(cx, cy, tailX, tailY, TCOL_WHITE);
    gfx.fillCircle(tailX, tailY, 2, SCOL_COPTER_RED);

    // Cabin fuselage & cyan cockpit nose
    int noseX = cx + (fx * 4) / 100;
    int noseY = cy + (fy * 4) / 100;
    gfx.fillCircle(cx, cy, 4, SCOL_COPTER_RED);
    gfx.fillCircle(noseX, noseY, 3, SCOL_BUS_GLASS);
    gfx.drawCircle(cx, cy, 4, TCOL_WHITE);

    // Spinning 4-blade main rotor (alternates '+' and 'x' via s.step)
    if ((s.step & 1) == 0) {
        gfx.drawFastHLine(cx - 11, cy, 23, TCOL_WHITE);
        gfx.drawFastVLine(cx, cy - 11, 23, TCOL_WHITE);
    } else {
        gfx.drawLine(cx - 8, cy - 8, cx + 8, cy + 8, 0xC618);
        gfx.drawLine(cx - 8, cy + 8, cx + 8, cy - 8, 0xC618);
    }
    gfx.fillCircle(cx, cy, 1, 0xFFE0); // Rotor hub
}

// -----------------------------------------------------------------------------
// 3. Airplane (48x48, frames 1..8 cruise + 9..11 takeoff climb)
// -----------------------------------------------------------------------------
inline void drawAirplaneSprite(LGFX_Device& gfx, int cx, int cy, const SimSprite& s) {
    uint8_t dir8 = (s.frame >= 1 && s.frame <= 8) ? s.frame : 3;
    int fx, fy;
    spriteDir8Vec(dir8, fx, fy);
    // Perpendicular right vector
    int rx = -fy;
    int ry = fx;

    // Takeoff frames (11 -> 10 -> 9) lift off shadow & scale up slightly
    int alt = (s.frame > 8) ? (12 - s.frame) * 3 : 10;
    int scale = (s.frame > 8) ? (75 + (12 - s.frame) * 8) : 100;

    auto pt = [&](int fwd, int side, int& ox, int& oy) {
        int sf = (fwd * scale) / 100;
        int ss = (side * scale) / 100;
        ox = cx + (fx * sf + rx * ss) / 100;
        oy = cy + (fy * sf + ry * ss) / 100;
    };

    int noseX, noseY, tailX, tailY;
    int wingLX, wingLY, wingRX, wingRY, wingMidX, wingMidY;
    int tailLX, tailLY, tailRX, tailRY;

    pt( 15,   0, noseX, noseY);
    pt(-14,   0, tailX, tailY);
    pt(  2,   0, wingMidX, wingMidY);
    pt( -4, -17, wingLX, wingLY);
    pt( -4,  17, wingRX, wingRY);
    pt(-14,  -7, tailLX, tailLY);
    pt(-14,   7, tailRX, tailRY);

    // Offset dark ground shadow
    gfx.fillTriangle(noseX + alt, noseY + alt, wingLX + alt, wingLY + alt, wingRX + alt, wingRY + alt, SCOL_SHADOW);
    gfx.drawLine(noseX + alt, noseY + alt, tailX + alt, tailY + alt, SCOL_SHADOW);

    // Swept main wings
    gfx.fillTriangle(wingMidX, wingMidY, wingLX, wingLY, tailX, tailY, SCOL_PLANE_WING);
    gfx.fillTriangle(wingMidX, wingMidY, wingRX, wingRY, tailX, tailY, SCOL_PLANE_WING);
    gfx.drawLine(wingMidX, wingMidY, wingLX, wingLY, TCOL_WHITE);
    gfx.drawLine(wingMidX, wingMidY, wingRX, wingRY, TCOL_WHITE);

    // Horizontal stabilizer tail wings
    gfx.drawLine(tailLX, tailLY, tailRX, tailRY, SCOL_PLANE_BODY);
    gfx.drawLine(tailLX, tailLY + 1, tailRX, tailRY + 1, SCOL_PLANE_TRIM);

    // Fuselage spine (thickened)
    gfx.drawLine(noseX, noseY, tailX, tailY, SCOL_PLANE_BODY);
    gfx.drawLine(noseX + 1, noseY, tailX + 1, tailY, SCOL_PLANE_BODY);
    gfx.drawLine(noseX, noseY + 1, tailX, tailY + 1, SCOL_PLANE_TRIM);
    gfx.fillCircle(noseX, noseY, 2, SCOL_PLANE_BODY);
    gfx.fillCircle(tailX, tailY, 2, SCOL_PLANE_TRIM);
}

// -----------------------------------------------------------------------------
// 4. Cargo Ship (48x48, 8 directions + animated wake)
// -----------------------------------------------------------------------------
inline void drawShipSprite(LGFX_Device& gfx, int cx, int cy, const SimSprite& s) {
    uint8_t dir8 = (s.frame >= 1 && s.frame <= 8) ? s.frame : 5;
    int fx, fy;
    spriteDir8Vec(dir8, fx, fy);
    int rx = -fy;
    int ry = fx;

    auto pt = [&](int fwd, int side, int& ox, int& oy) {
        ox = cx + (fx * fwd + rx * side) / 100;
        oy = cy + (fy * fwd + ry * side) / 100;
    };

    // Animated V-shaped white water wake behind stern
    int wakeLen = 18 + (s.step & 3) * 2;
    int sternX, sternY, wLX, wLY, wRX, wRY;
    pt(-13, 0, sternX, sternY);
    pt(-wakeLen, -8, wLX, wLY);
    pt(-wakeLen,  8, wRX, wRY);
    gfx.drawLine(sternX, sternY, wLX, wLY, TCOL_WATER_WAVE);
    gfx.drawLine(sternX, sternY, wRX, wRY, TCOL_WATER_WAVE);

    // Hull polygon (pointed bow + rectangular midsection)
    int bowX, bowY, midLX, midLY, midRX, midRY, stLX, stLY, stRX, stRY;
    pt( 15,  0, bowX, bowY);
    pt(  7, -5, midLX, midLY);
    pt(  7,  5, midRX, midRY);
    pt(-13, -5, stLX, stLY);
    pt(-13,  5, stRX, stRY);

    gfx.fillTriangle(bowX, bowY, midLX, midLY, midRX, midRY, SCOL_SHIP_HULL);
    gfx.fillTriangle(midLX, midLY, midRX, midRY, stLX, stLY, SCOL_SHIP_HULL);
    gfx.fillTriangle(midRX, midRY, stLX, stLY, stRX, stRY, SCOL_SHIP_HULL);

    // Deck outline
    gfx.drawLine(bowX, bowY, midLX, midLY, TCOL_WHITE);
    gfx.drawLine(bowX, bowY, midRX, midRY, TCOL_WHITE);
    gfx.drawLine(midLX, midLY, stLX, stLY, SCOL_SHIP_DECK);
    gfx.drawLine(midRX, midRY, stRX, stRY, SCOL_SHIP_DECK);

    // Colorful cargo containers along deck
    int c1x, c1y, c2x, c2y, brX, brY;
    pt( 3, 0, c1x, c1y);
    pt(-2, 0, c2x, c2y);
    pt(-8, 0, brX, brY);
    gfx.fillRect(c1x - 2, c1y - 2, 5, 5, 0xFD20); // Orange container
    gfx.fillRect(c2x - 2, c2y - 2, 5, 5, 0x4DDF); // Blue container
    gfx.fillRect(brX - 3, brY - 3, 6, 6, TCOL_WHITE); // White bridge cabin
    gfx.drawRect(brX - 3, brY - 3, 6, 6, 0x4208);
}

// -----------------------------------------------------------------------------
// 5. Monster / Godzilla (48x48, frames 1..16: 4 dirs x 3 walk + 4 roar frames)
// -----------------------------------------------------------------------------
inline void drawMonsterSprite(LGFX_Device& gfx, int cx, int cy, const SimSprite& s) {
    bool isRoar = (s.frame >= 13 && s.frame <= 16);
    int dir = isRoar ? (s.frame - 13) : ((s.frame - 1) / 3);
    int walk = isRoar ? 1 : ((s.frame - 1) % 3);
    int legSwing = (walk == 0) ? -3 : ((walk == 2) ? 3 : 0);

    // Shadow under kaiju feet
    gfx.fillCircle(cx, cy + 12, 10, SCOL_SHADOW);

    // Facing direction offsets (0:N, 1:E, 2:S, 3:W)
    int faceX = (dir == 1) ? 1 : ((dir == 3) ? -1 : 0);
    int faceY = (dir == 2) ? 1 : ((dir == 0) ? -1 : 0);

    // Sweeping tail opposite facing direction
    int tailBaseX = cx - faceX * 6;
    int tailBaseY = cy + 6 - faceY * 4;
    int tailTipX  = cx - faceX * 18 + ((walk - 1) * 2);
    int tailTipY  = cy + 12 - faceY * 10;
    gfx.fillTriangle(tailBaseX - 3, tailBaseY - 3, tailBaseX + 3, tailBaseY + 3, tailTipX, tailTipY, SCOL_KAIJU_DARK);
    gfx.drawPixel((tailBaseX + tailTipX) / 2, (tailBaseY + tailTipY) / 2 - 2, SCOL_KAIJU_SPIKE);

    // Stomping legs
    gfx.fillRect(cx - 7, cy + 6 + legSwing, 5, 9, SCOL_KAIJU_DARK);
    gfx.fillRect(cx + 2, cy + 6 - legSwing, 5, 9, SCOL_KAIJU_DARK);

    // Torso & pale belly
    gfx.fillCircle(cx, cy + 1, 9, SCOL_KAIJU_SKIN);
    gfx.drawCircle(cx, cy + 1, 9, SCOL_KAIJU_DARK);
    gfx.fillCircle(cx + faceX * 2, cy + 3, 5, SCOL_KAIJU_BELLY);

    // Yellow dorsal spikes along back
    for (int i = -1; i <= 1; i++) {
        int sx = cx - faceX * 7 + (faceX == 0 ? i * 3 : 0);
        int sy = cy - 4 + i * 4;
        gfx.fillTriangle(sx - 2, sy + 2, sx, sy - 3, sx + 2, sy + 2, SCOL_KAIJU_SPIKE);
    }

    // Clawed arms
    gfx.fillRect(cx + faceX * 7 - 2, cy - 1 + legSwing / 2, 5, 3, SCOL_KAIJU_SKIN);
    gfx.drawPixel(cx + faceX * 10, cy - 1 + legSwing / 2, TCOL_WHITE);

    // Head + glowing red eyes
    int hx = cx + faceX * 5;
    int hy = cy - 10 + faceY * 2;
    gfx.fillCircle(hx, hy, 6, SCOL_KAIJU_SKIN);
    gfx.drawCircle(hx, hy, 6, SCOL_KAIJU_DARK);
    // Snout
    gfx.fillRect(hx + faceX * 4 - 2, hy - 2, 6, 4, SCOL_KAIJU_SKIN);
    // Red eyes
    gfx.fillRect(hx + faceX * 2 - 2, hy - 3, 2, 2, 0xF800);
    if (faceX == 0) {
        gfx.fillRect(hx + 1, hy - 3, 2, 2, 0xF800);
    }

    // Fire breath burst on roar frames (13..16)
    if (isRoar) {
        int bx = hx + faceX * 8;
        int by = hy + faceY * 6;
        int ex = hx + faceX * 20;
        int ey = hy + faceY * 16;
        gfx.fillTriangle(bx, by, ex - 4, ey - 4, ex + 4, ey + 4, SCOL_BLAST_ORG);
        gfx.drawLine(bx, by, ex, ey, SCOL_BLAST_YEL);
    }
}

// -----------------------------------------------------------------------------
// 6. Tornado (48x48, 3-frame spinning funnel + orbiting debris)
// -----------------------------------------------------------------------------
inline void drawTornadoSprite(LGFX_Device& gfx, int cx, int cy, const SimSprite& s) {
    int f = (s.frame >= 1 && s.frame <= 3) ? (s.frame - 1) : 0;
    int wobble[3] = { -3, 0, 3 };

    // Funnel rings tapering from wide storm top down to narrow vortex tip
    for (int i = 0; i < 9; i++) {
        int y = cy - 18 + i * 4;
        int r = 16 - (i * 14) / 8;
        if (r < 2) r = 2;
        int wx = wobble[(f + i) % 3];
        uint16_t col = ((i + f) & 1) ? SCOL_TORNADO_DK : SCOL_TORNADO_LT;
        gfx.fillRect(cx + wx - r, y, r * 2, 4, col);
        gfx.drawFastHLine(cx + wx - r + 1, y, (r * 2) - 2, TCOL_WHITE);
    }

    // Orbiting debris specks
    static const int8_t debX[6] = { -16, 15, -11, 13, -7, 9 };
    static const int8_t debY[6] = { -14, -10, -2, 2, 10, 12 };
    for (int i = 0; i < 6; i++) {
        int dx = debX[(i + f * 2) % 6];
        int dy = debY[i];
        gfx.fillRect(cx + dx, cy + dy, 2, 2, (i & 1) ? 0x6283 : 0xFFE0);
    }
}

// -----------------------------------------------------------------------------
// 7. Explosion (48x48, 6-frame blast & smoke sequence)
// -----------------------------------------------------------------------------
inline void drawExplosionSprite(LGFX_Device& gfx, int cx, int cy, const SimSprite& s) {
    switch (s.frame) {
        case 1:
            // Initial blinding flash
            gfx.fillCircle(cx, cy, 8, SCOL_BLAST_ORG);
            gfx.fillCircle(cx, cy, 5, SCOL_BLAST_YEL);
            gfx.fillCircle(cx, cy, 3, SCOL_BLAST_CORE);
            break;
        case 2:
            // Expanding fireball
            gfx.fillCircle(cx, cy, 14, SCOL_BLAST_RED);
            gfx.fillCircle(cx, cy, 10, SCOL_BLAST_ORG);
            gfx.fillCircle(cx, cy, 6, SCOL_BLAST_YEL);
            gfx.fillCircle(cx, cy, 3, SCOL_BLAST_CORE);
            break;
        case 3:
            // Peak multi-lobe explosion with flying sparks
            gfx.fillCircle(cx - 7, cy - 5, 10, SCOL_BLAST_RED);
            gfx.fillCircle(cx + 8, cy - 4, 10, SCOL_BLAST_RED);
            gfx.fillCircle(cx - 5, cy + 7, 10, SCOL_BLAST_RED);
            gfx.fillCircle(cx + 6, cy + 6, 9, SCOL_BLAST_RED);
            gfx.fillCircle(cx, cy, 13, SCOL_BLAST_ORG);
            gfx.fillCircle(cx, cy, 8, SCOL_BLAST_YEL);
            gfx.fillCircle(cx, cy, 4, SCOL_BLAST_CORE);
            gfx.drawPixel(cx - 17, cy - 12, SCOL_BLAST_YEL);
            gfx.drawPixel(cx + 18, cy - 10, SCOL_BLAST_YEL);
            gfx.drawPixel(cx - 15, cy + 15, SCOL_BLAST_ORG);
            gfx.drawPixel(cx + 16, cy + 14, SCOL_BLAST_ORG);
            break;
        case 4:
            // Smoke ring overtaking fading core
            gfx.fillCircle(cx - 8, cy - 7, 10, SCOL_SMOKE_DK);
            gfx.fillCircle(cx + 9, cy - 6, 10, SCOL_SMOKE_DK);
            gfx.fillCircle(cx - 7, cy + 8, 9, SCOL_SMOKE_DK);
            gfx.fillCircle(cx + 8, cy + 7, 9, SCOL_SMOKE_DK);
            gfx.fillCircle(cx, cy, 9, SCOL_BLAST_RED);
            gfx.fillCircle(cx, cy, 5, SCOL_BLAST_ORG);
            break;
        case 5:
            // Dispersing billowing smoke clouds
            gfx.fillCircle(cx - 10, cy - 9, 8, SCOL_SMOKE_DK);
            gfx.fillCircle(cx + 11, cy - 8, 8, SCOL_SMOKE_LT);
            gfx.fillCircle(cx - 9, cy + 10, 7, SCOL_SMOKE_LT);
            gfx.fillCircle(cx + 10, cy + 9, 7, SCOL_SMOKE_DK);
            gfx.drawCircle(cx, cy, 12, SCOL_SMOKE_LT);
            break;
        case 6:
            // Fading thin ash rings
            gfx.drawCircle(cx - 11, cy - 10, 5, SCOL_SMOKE_LT);
            gfx.drawCircle(cx + 12, cy - 9, 5, SCOL_SMOKE_LT);
            gfx.drawCircle(cx - 10, cy + 11, 4, SCOL_SMOKE_DK);
            gfx.drawCircle(cx + 11, cy + 10, 4, SCOL_SMOKE_DK);
            break;
        default:
            break;
    }
}

// -----------------------------------------------------------------------------
// Single Procedural Sprite Dispatcher (used directly or as SpriteManager fallback)
// -----------------------------------------------------------------------------
inline void drawProceduralSprite(LGFX_Device& gfx, int cx, int cy, const SimSprite& s) {
    switch (s.type) {
        case SPRITE_TRAIN:      drawTrainSprite(gfx, cx, cy, s);     break;
        case SPRITE_HELICOPTER: drawCopterSprite(gfx, cx, cy, s);    break;
        case SPRITE_AIRPLANE:   drawAirplaneSprite(gfx, cx, cy, s);  break;
        case SPRITE_SHIP:       drawShipSprite(gfx, cx, cy, s);      break;
        case SPRITE_MONSTER:    drawMonsterSprite(gfx, cx, cy, s);   break;
        case SPRITE_TORNADO:    drawTornadoSprite(gfx, cx, cy, s);   break;
        case SPRITE_EXPLOSION:  drawExplosionSprite(gfx, cx, cy, s); break;
        case SPRITE_BUS:        drawBusSprite(gfx, cx, cy, s);       break;
        default: break;
    }
}

// -----------------------------------------------------------------------------
// Master Sprite Overlay Renderer (clipped cleanly to viewport rectangle)
// -----------------------------------------------------------------------------
inline void renderAllSprites(LGFX_Device& gfx,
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

        // Viewport frustum culling
        int halfW = (s.width > 0 ? s.width : 48) / 2 + 4;
        int halfH = (s.height > 0 ? s.height : 48) / 2 + 4;
        if (cx + halfW < viewX || cx - halfW >= viewX + viewW ||
            cy + halfH < viewY || cy - halfH >= viewY + viewH) {
            continue;
        }

        drawProceduralSprite(gfx, cx, cy, s);
    }

    gfx.clearClipRect();
}
