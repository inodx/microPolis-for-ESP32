#include "micropolis_engine.h"
#include <stdlib.h>

// =============================================================================
// Micropolis Dynamic Sprite Subsystem (Ported from MicropolisCore sprite.cpp)
// Supports all 8 canonical sprite types with fixed-pool zero-heap allocation:
//   SPRITE_TRAIN (1), SPRITE_HELICOPTER (2), SPRITE_AIRPLANE (3),
//   SPRITE_SHIP (4), SPRITE_MONSTER (5), SPRITE_TORNADO (6),
//   SPRITE_EXPLOSION (7), SPRITE_BUS (8)
// =============================================================================

static constexpr int16_t WORLD_W_PX = WORLD_X * 16; // 1920 px
static constexpr int16_t WORLD_H_PX = WORLD_Y * 16; // 1600 px

// 8-direction unit vectors (index 1..8: N, NE, E, SE, S, SW, W, NW)
static const int8_t kDir8X[9] = {  0,  0,  1,  1,  1,  0, -1, -1, -1 };
static const int8_t kDir8Y[9] = {  0, -1, -1,  0,  1,  1,  1,  0, -1 };

// 4-direction unit vectors (index 0..3: N, E, S, W)
static const int8_t kDir4X[4] = {  0,  1,  0, -1 };
static const int8_t kDir4Y[4] = { -1,  0,  1,  0 };

static inline int16_t abs16(int16_t v) {
    return (v < 0) ? (int16_t)(-v) : v;
}

static inline int16_t getSpriteDistance(int16_t x1, int16_t y1, int16_t x2, int16_t y2) {
    return abs16(x1 - x2) + abs16(y1 - y2);
}

// Canonical 8-direction bearing (1..8: N, NE, E, SE, S, SW, W, NW)
static int16_t getSpriteDir(int16_t orgX, int16_t orgY, int16_t desX, int16_t desY) {
    int16_t dx = desX - orgX;
    int16_t dy = desY - orgY;
    int16_t adx = abs16(dx);
    int16_t ady = abs16(dy);

    if (adx == 0 && ady == 0) return 1;

    if (adx > ady * 2) {
        return (dx > 0) ? 3 : 7; // E or W
    }
    if (ady > adx * 2) {
        return (dy > 0) ? 5 : 1; // S or N
    }
    if (dx > 0) {
        return (dy < 0) ? 2 : 4; // NE or SE
    }
    return (dy < 0) ? 8 : 6;     // NW or SW
}

// Smooth 1-step turn from current 8-dir heading p (1..8) toward desired d (1..8)
static int16_t turnTo(int16_t p, int16_t d) {
    if (p == d) return p;
    if (p < d) {
        if (d - p < 4) return (int16_t)(p + 1);
        return (p == 1) ? 8 : (int16_t)(p - 1);
    }
    if (p - d < 4) return (int16_t)(p - 1);
    return (p == 8) ? 1 : (int16_t)(p + 1);
}

static inline bool isShipNavigable(uint16_t tid) {
    return isWater(tid) ||
           tid == HBRIDGE || tid == VBRIDGE ||
           tid == BRWH || tid == BRWV ||
           (tid >= HBRDG0 && tid <= HBRDG3) ||
           (tid >= VBRDG0 && tid <= VBRDG3) ||
           tid == HPOWER || tid == VPOWER ||
           tid == HRAIL || tid == VRAIL;
}

static inline uint8_t frameFor4DirTurn(int16_t oldDir, int16_t newDir) {
    if (oldDir == newDir || ((oldDir + 2) & 3) == newDir) {
        return (newDir == 0 || newDir == 2) ? 1 : 2; // 1: Vertical, 2: Horizontal
    }
    // Corner diagonal frame: 3 = '/' (N<->E or S<->W), 4 = '\' (N<->W or S<->E)
    if ((oldDir == 0 && newDir == 1) || (oldDir == 1 && newDir == 0) ||
        (oldDir == 2 && newDir == 3) || (oldDir == 3 && newDir == 2)) {
        return 4;
    }
    return 3;
}

// -----------------------------------------------------------------------------
// Pool Management
// -----------------------------------------------------------------------------
void MicropolisEngine::clearSprites() {
    memset(sprites, 0, sizeof(sprites));
    spriteCycle = 0;
    hasOpenBridge = false;
}

bool MicropolisEngine::hasActiveSprites() const {
    for (int i = 0; i < MAX_SPRITES; i++) {
        if (sprites[i].frame != 0) return true;
    }
    return false;
}

SimSprite* MicropolisEngine::getSprite(SpriteType type) {
    for (int i = 0; i < MAX_SPRITES; i++) {
        if (sprites[i].frame != 0 && sprites[i].type == type) {
            return &sprites[i];
        }
    }
    return nullptr;
}

void MicropolisEngine::initSprite(SimSprite& s, SpriteType type, int16_t x, int16_t y) {
    memset(&s, 0, sizeof(SimSprite));
    s.type    = type;
    s.x       = x;
    s.y       = y;
    s.origX   = x;
    s.origY   = y;
    s.control = -1;

    switch (type) {
        case SPRITE_TRAIN:
            s.width   = 32;
            s.height  = 32;
            s.xOffset = -16;
            s.yOffset = -16;
            s.xHot    = 0;
            s.yHot    = 0;
            s.frame   = 1;
            s.dir     = 4; // Unset until first rail scan
            s.count   = 0;
            break;

        case SPRITE_BUS:
            s.width   = 32;
            s.height  = 32;
            s.xOffset = -16;
            s.yOffset = -16;
            s.xHot    = 0;
            s.yHot    = 0;
            s.frame   = 1;
            s.dir     = 4;
            s.speed   = 4;
            s.count   = 0;
            break;

        case SPRITE_HELICOPTER:
            s.width   = 32;
            s.height  = 32;
            s.xOffset = -16;
            s.yOffset = -16;
            s.xHot    = 0;
            s.yHot    = 0;
            s.frame   = 5;
            s.count   = 150 + (int16_t)simRandom(100);
            s.destX   = (int16_t)(simRandom(WORLD_X - 20) + 10) * 16 + 8;
            s.destY   = (int16_t)(simRandom(WORLD_Y - 20) + 10) * 16 + 8;
            break;

        case SPRITE_AIRPLANE:
            s.width   = 48;
            s.height  = 48;
            s.xOffset = -24;
            s.yOffset = -24;
            s.xHot    = 0;
            s.yHot    = 0;
            if (x > (WORLD_W_PX / 2)) {
                s.frame = 7; // Fly West
                s.destX = 0;
            } else {
                s.frame = 11; // Takeoff heading East (11 -> 10 -> 9 -> 3)
                s.destX = WORLD_W_PX - 16;
            }
            s.destY = (int16_t)(simRandom(WORLD_Y - 16) + 8) * 16 + 8;
            break;

        case SPRITE_SHIP:
            s.width   = 48;
            s.height  = 48;
            s.xOffset = -24;
            s.yOffset = -24;
            s.xHot    = 0;
            s.yHot    = 0;
            s.frame   = 5; // Default South
            s.newDir  = 5;
            s.dir     = 5;
            s.count   = 1;
            break;

        case SPRITE_MONSTER:
            s.width   = 48;
            s.height  = 48;
            s.xOffset = -24;
            s.yOffset = -24;
            s.xHot    = 0;
            s.yHot    = 0;
            s.frame   = 1;
            s.dir     = 1; // East
            s.step    = 0;
            s.count   = 180;
            s.flag    = 0; // 0 = rampaging, 1 = returning to water
            s.destX   = (WORLD_X / 2) * 16;
            s.destY   = (WORLD_Y / 2) * 16;
            break;

        case SPRITE_TORNADO:
            s.width   = 48;
            s.height  = 48;
            s.xOffset = -24;
            s.yOffset = -24;
            s.xHot    = 0;
            s.yHot    = 0;
            s.frame   = 1;
            s.count   = 160;
            s.dir     = (int16_t)(simRandom(8) + 1);
            break;

        case SPRITE_EXPLOSION:
            s.width   = 48;
            s.height  = 48;
            s.xOffset = -24;
            s.yOffset = -24;
            s.xHot    = 0;
            s.yHot    = 0;
            s.frame   = 1;
            s.step    = 0;
            break;

        default:
            s.frame = 0;
            break;
    }
}

SimSprite* MicropolisEngine::makeSprite(SpriteType type, int16_t x, int16_t y) {
    // All sprites except EXPLOSION are singletons (one active per type)
    if (type != SPRITE_EXPLOSION) {
        SimSprite* existing = getSprite(type);
        if (existing) {
            initSprite(*existing, type, x, y);
            return existing;
        }
    }

    for (int i = 0; i < MAX_SPRITES; i++) {
        if (sprites[i].frame == 0) {
            initSprite(sprites[i], type, x, y);
            return &sprites[i];
        }
    }
    return nullptr;
}

// -----------------------------------------------------------------------------
// Helpers: Tile Access, Bounds, Collision, Destruction, Drawbridge
// -----------------------------------------------------------------------------
int16_t MicropolisEngine::getSpriteChar(int16_t px, int16_t py) const {
    int16_t tx = px >> 4;
    int16_t ty = py >> 4;
    if (tx < 0 || tx >= WORLD_X || ty < 0 || ty >= WORLD_Y) {
        return -1;
    }
    return (int16_t)(map[ty][tx] & TILE_MASK);
}

bool MicropolisEngine::spriteNotInBounds(const SimSprite& s) const {
    int16_t hx = s.x + s.xHot;
    int16_t hy = s.y + s.yHot;
    return hx < 0 || hy < 0 || hx >= WORLD_W_PX || hy >= WORLD_H_PX;
}

bool MicropolisEngine::checkSpriteCollision(const SimSprite& s1, const SimSprite& s2) const {
    if (s1.frame == 0 || s2.frame == 0) return false;
    int16_t dx = abs16((s1.x + s1.xHot) - (s2.x + s2.xHot));
    int16_t dy = abs16((s1.y + s1.yHot) - (s2.y + s2.yHot));
    return dx < 30 && dy < 30;
}

void MicropolisEngine::startFire(int16_t tileX, int16_t tileY) {
    if (tileX < 0 || tileX >= WORLD_X || tileY < 0 || tileY >= WORLD_Y) return;
    uint16_t raw = map[tileY][tileX];
    uint16_t tid = raw & TILE_MASK;
    if (isWater(raw) || tid == DIRT) return;
    if ((raw & BURNBIT) || (raw & BULLBIT)) {
        map[tileY][tileX] = (uint16_t)(FIRE + simRandom(8)) | ANIMBIT | BULLBIT;
    }
}

void MicropolisEngine::destroyMapTile(int16_t px, int16_t py) {
    int16_t tx = px >> 4;
    int16_t ty = py >> 4;
    if (tx < 0 || tx >= WORLD_X || ty < 0 || ty >= WORLD_Y) return;

    uint16_t raw = map[ty][tx];
    uint16_t tid = raw & TILE_MASK;
    if (isWater(raw) || tid == DIRT) return;
    if (tid >= FIREBASE && tid <= LASTFIRE) return;
    if (isWaterBridge(raw)) {
        map[ty][tx] = RIVER;
        fixAdjacentConnections(tx, ty);
        doPowerScan();
        return;
    }

    // If hitting a zone center, turn its footprint into rubble/fire cleanly
    if (raw & ZONEBIT) {
        int startD = -1;
        int endD = 1;
        if (tid == POWERPLANT || tid == COALBASE ||
            tid == NUCLEAR || tid == NUCLEARBASE ||
            tid == STADIUM || tid == FULLSTADIUM || tid == STADIUMBASE ||
            tid == PORT || tid == PORTBASE) {
            endD = 2;
        } else if (tid == AIRPORT || tid == AIRPORTBASE) {
            endD = 4;
        }

        for (int dy = startD; dy <= endD; dy++) {
            for (int dx = startD; dx <= endD; dx++) {
                int16_t nx = tx + dx;
                int16_t ny = ty + dy;
                if (nx >= 0 && nx < WORLD_X && ny >= 0 && ny < WORLD_Y) {
                    if (simRandom(4) == 0) {
                        map[ny][nx] = (uint16_t)(FIRE + simRandom(8)) | ANIMBIT | BULLBIT;
                    } else {
                        map[ny][nx] = (uint16_t)(RUBBLE + simRandom(4)) | BULLBIT;
                    }
                }
            }
        }
        doPowerScan();
        return;
    }

    if ((raw & BURNBIT) || (raw & BULLBIT)) {
        if (simRandom(3) == 0) {
            map[ty][tx] = (uint16_t)(FIRE + simRandom(8)) | ANIMBIT | BULLBIT;
        } else {
            map[ty][tx] = (uint16_t)(RUBBLE + simRandom(4)) | BULLBIT;
        }
        fixAdjacentConnections(tx, ty);
        doPowerScan();
    }
}

void MicropolisEngine::explodeSprite(SimSprite& s) {
    if (s.frame == 0) return;
    int16_t ex = s.x + s.xHot;
    int16_t ey = s.y + s.yHot;
    SpriteType origType = s.type;
    s.frame = 0;

    int16_t tx = ex >> 4;
    int16_t ty = ey >> 4;
    switch (origType) {
        case SPRITE_AIRPLANE:
            sendMessage(MESSAGE_PLANE_CRASHED, tx, ty, true, true);
            break;
        case SPRITE_SHIP:
            sendMessage(MESSAGE_SHIP_CRASHED, tx, ty, true, true);
            break;
        case SPRITE_TRAIN:
        case SPRITE_BUS:
            sendMessage(MESSAGE_TRAIN_CRASHED, tx, ty, true, true);
            break;
        case SPRITE_HELICOPTER:
            sendMessage(MESSAGE_HELICOPTER_CRASHED, tx, ty, true, true);
            break;
        default:
            sendMessage(MESSAGE_EXPLOSION_REPORTED, tx, ty, true, true);
            break;
    }

    makeExplosionAt(ex, ey);
    destroyMapTile(ex, ey);
}

bool MicropolisEngine::tryOpenBridge(const SimSprite& s) {
    int16_t stx = (s.x + s.xHot) >> 4;
    int16_t sty = (s.y + s.yHot) >> 4;
    bool opened = false;

    for (int dy = -2; dy <= 2; dy++) {
        for (int dx = -2; dx <= 2; dx++) {
            int16_t nx = stx + dx;
            int16_t ny = sty + dy;
            if (nx < 0 || nx >= WORLD_X || ny < 0 || ny >= WORLD_Y) continue;
            uint16_t tid = map[ny][nx] & TILE_MASK;
            if (tid == HBRIDGE || (tid >= HBRDG0 && tid < HBRDG3)) {
                uint16_t nextTid = (tid == HBRIDGE) ? HBRDG0 : (uint16_t)(tid + 1);
                map[ny][nx] = nextTid | BULLBIT;
                hasOpenBridge = true;
                opened = true;
            } else if (tid == VBRIDGE || (tid >= VBRDG0 && tid < VBRDG3)) {
                uint16_t nextTid = (tid == VBRIDGE) ? VBRDG0 : (uint16_t)(tid + 1);
                map[ny][nx] = nextTid | BULLBIT;
                hasOpenBridge = true;
                opened = true;
            }
        }
    }
    return opened;
}

// -----------------------------------------------------------------------------
// Sprite Generators (Public API & Simulation Triggers)
// -----------------------------------------------------------------------------
void MicropolisEngine::generateTrain(int16_t tileX, int16_t tileY) {
    if (getSprite(SPRITE_TRAIN) != nullptr) return;
    if (tileX < 0 || tileX >= WORLD_X || tileY < 0 || tileY >= WORLD_Y) return;
    if (!isRail(map[tileY][tileX])) return;
    makeSprite(SPRITE_TRAIN, (int16_t)(tileX * 16 + 8), (int16_t)(tileY * 16 + 8));
}

void MicropolisEngine::generateBus(int16_t tileX, int16_t tileY) {
    if (getSprite(SPRITE_BUS) != nullptr) return;
    if (tileX < 0 || tileX >= WORLD_X || tileY < 0 || tileY >= WORLD_Y) return;
    if (!isRoad(map[tileY][tileX])) return;
    makeSprite(SPRITE_BUS, (int16_t)(tileX * 16 + 8), (int16_t)(tileY * 16 + 8));
}

void MicropolisEngine::generateShip() {
    if (getSprite(SPRITE_SHIP) != nullptr) return;

    // Search map edges (top/bottom/left/right) for navigable river/channel water
    for (int x = 4; x < WORLD_X - 4; x++) {
        if (isWater(map[0][x])) {
            SimSprite* s = makeSprite(SPRITE_SHIP, (int16_t)(x * 16 + 8), 8);
            if (s) { s->dir = 5; s->newDir = 5; s->frame = 5; }
            return;
        }
    }
    for (int x = 4; x < WORLD_X - 4; x++) {
        if (isWater(map[WORLD_Y - 1][x])) {
            SimSprite* s = makeSprite(SPRITE_SHIP, (int16_t)(x * 16 + 8), (int16_t)((WORLD_Y - 1) * 16 + 8));
            if (s) { s->dir = 1; s->newDir = 1; s->frame = 1; }
            return;
        }
    }
    for (int y = 4; y < WORLD_Y - 4; y++) {
        if (isWater(map[y][0])) {
            SimSprite* s = makeSprite(SPRITE_SHIP, 8, (int16_t)(y * 16 + 8));
            if (s) { s->dir = 3; s->newDir = 3; s->frame = 3; }
            return;
        }
    }
    for (int y = 4; y < WORLD_Y - 4; y++) {
        if (isWater(map[y][WORLD_X - 1])) {
            SimSprite* s = makeSprite(SPRITE_SHIP, (int16_t)((WORLD_X - 1) * 16 + 8), (int16_t)(y * 16 + 8));
            if (s) { s->dir = 7; s->newDir = 7; s->frame = 7; }
            return;
        }
    }
}

void MicropolisEngine::generatePlane(int16_t tileX, int16_t tileY) {
    if (getSprite(SPRITE_AIRPLANE) != nullptr) return;
    if (tileX < 0 || tileX >= WORLD_X || tileY < 0 || tileY >= WORLD_Y) return;
    makeSprite(SPRITE_AIRPLANE, (int16_t)(tileX * 16 + 8), (int16_t)(tileY * 16 + 8));
}

void MicropolisEngine::generateCopter(int16_t tileX, int16_t tileY) {
    if (getSprite(SPRITE_HELICOPTER) != nullptr) return;
    if (tileX < 0 || tileX >= WORLD_X || tileY < 0 || tileY >= WORLD_Y) return;
    makeSprite(SPRITE_HELICOPTER, (int16_t)(tileX * 16 + 8), (int16_t)(tileY * 16 + 8));
}

void MicropolisEngine::makeMonster() {
    if (getSprite(SPRITE_MONSTER) != nullptr) return;

    // Prefer spawning near river/water (classic Godzilla emergence from water)
    int16_t spawnX = (int16_t)((WORLD_X / 2) * 16 + 8);
    int16_t spawnY = (int16_t)((WORLD_Y / 2) * 16 + 8);
    for (int tries = 0; tries < 200; tries++) {
        int16_t tx = (int16_t)(simRandom(WORLD_X - 16) + 8);
        int16_t ty = (int16_t)(simRandom(WORLD_Y - 16) + 8);
        if (isWater(map[ty][tx])) {
            spawnX = (int16_t)(tx * 16 + 8);
            spawnY = (int16_t)(ty * 16 + 8);
            break;
        }
    }

    SimSprite* m = makeSprite(SPRITE_MONSTER, spawnX, spawnY);
    if (!m) return;

    sendMessage(MESSAGE_MONSTER_SIGHTED, (int16_t)(spawnX >> 4), (int16_t)(spawnY >> 4), true, true);

    // Aim toward the first developed zone found, or city center
    for (int y = 4; y < WORLD_Y - 4; y += 2) {
        for (int x = 4; x < WORLD_X - 4; x += 2) {
            if (map[y][x] & ZONEBIT) {
                m->destX = (int16_t)(x * 16 + 8);
                m->destY = (int16_t)(y * 16 + 8);
                return;
            }
        }
    }
}

void MicropolisEngine::makeTornado() {
    if (getSprite(SPRITE_TORNADO) != nullptr) return;
    int16_t sx = (int16_t)(simRandom(WORLD_X - 24) + 12) * 16 + 8;
    int16_t sy = (int16_t)(simRandom(WORLD_Y - 24) + 12) * 16 + 8;
    if (makeSprite(SPRITE_TORNADO, sx, sy) != nullptr) {
        sendMessage(MESSAGE_TORNADO_SIGHTED, (int16_t)(sx >> 4), (int16_t)(sy >> 4), true, true);
    }
}

void MicropolisEngine::makeExplosion(int16_t tileX, int16_t tileY) {
    makeExplosionAt((int16_t)(tileX * 16 + 8), (int16_t)(tileY * 16 + 8));
}

void MicropolisEngine::makeExplosionAt(int16_t px, int16_t py) {
    makeSprite(SPRITE_EXPLOSION, px, py);
}

void MicropolisEngine::setFire() {
    for (int tries = 0; tries < 40; tries++) {
        int16_t x = (int16_t)simRandom(WORLD_X);
        int16_t y = (int16_t)simRandom(WORLD_Y);
        uint16_t raw = map[y][x];
        if ((raw & ZONEBIT) == 0 && (raw & BURNBIT) != 0) {
            uint16_t tid = raw & TILE_MASK;
            if (tid >= LHTHR && tid <= LASTZONE) {
                map[y][x] = (uint16_t)(FIRE + simRandom(8)) | ANIMBIT | BULLBIT;
                sendMessage(MESSAGE_FIRE_REPORTED, x, y, true, true);
                return;
            }
        }
    }
}

void MicropolisEngine::triggerRandomDisaster() {
    uint32_t r = simRandom(4);
    if (r < 2) {
        setFire();
    } else if (r == 2) {
        makeMonster();
    } else {
        makeTornado();
    }
}

// -----------------------------------------------------------------------------
// Per-Type Sprite Update Handlers
// -----------------------------------------------------------------------------
void MicropolisEngine::doTrainSprite(SimSprite& s) {
    // At tile center (x % 16 == 8 && y % 16 == 8), pick next connected rail direction
    if (((s.x & 15) == 8) && ((s.y & 15) == 8)) {
        int16_t curTid = getSpriteChar(s.x, s.y);
        if (curTid < 0 || !isRail((uint16_t)curTid)) {
            s.frame = 0; // Derail / track removed
            return;
        }

        // Order: straight, right, left, then reverse (dead-end U-turn)
        int16_t baseDir = (s.dir >= 0 && s.dir < 4) ? s.dir : (int16_t)simRandom(4);
        int16_t cand[4] = {
            baseDir,
            (int16_t)((baseDir + 1) & 3),
            (int16_t)((baseDir + 3) & 3),
            (int16_t)((baseDir + 2) & 3)
        };
        // Randomly swap left/right preference at junctions
        if (simRandom(2) == 0) {
            int16_t tmp = cand[1];
            cand[1] = cand[2];
            cand[2] = tmp;
        }

        int16_t chosen = -1;
        for (int i = 0; i < 4; i++) {
            int16_t nx = (int16_t)(s.x + kDir4X[cand[i]] * 16);
            int16_t ny = (int16_t)(s.y + kDir4Y[cand[i]] * 16);
            int16_t ntid = getSpriteChar(nx, ny);
            if (ntid >= 0 && isRail((uint16_t)ntid)) {
                chosen = cand[i];
                break;
            }
        }

        if (chosen < 0) {
            s.frame = 0; // Isolated single rail tile
            return;
        }

        s.frame = frameFor4DirTurn(baseDir, chosen);
        s.dir = chosen;
    }

    if (s.dir >= 0 && s.dir < 4) {
        s.x += (int16_t)(kDir4X[s.dir] * 4);
        s.y += (int16_t)(kDir4Y[s.dir] * 4);
    }

    if (spriteNotInBounds(s)) {
        s.frame = 0;
    }
}

void MicropolisEngine::doBusSprite(SimSprite& s) {
    if (((s.x & 15) == 8) && ((s.y & 15) == 8)) {
        int16_t curTid = getSpriteChar(s.x, s.y);
        if (curTid < 0 || !isRoad((uint16_t)curTid)) {
            s.frame = 0;
            return;
        }

        int16_t baseDir = (s.dir >= 0 && s.dir < 4) ? s.dir : (int16_t)simRandom(4);
        int16_t cand[4] = {
            baseDir,
            (int16_t)((baseDir + 1) & 3),
            (int16_t)((baseDir + 3) & 3),
            (int16_t)((baseDir + 2) & 3)
        };
        if (simRandom(2) == 0) {
            int16_t tmp = cand[1];
            cand[1] = cand[2];
            cand[2] = tmp;
        }

        int16_t chosen = -1;
        for (int i = 0; i < 4; i++) {
            int16_t nx = (int16_t)(s.x + kDir4X[cand[i]] * 16);
            int16_t ny = (int16_t)(s.y + kDir4Y[cand[i]] * 16);
            int16_t ntid = getSpriteChar(nx, ny);
            bool openDrawbridge = (ntid >= HBRDG0 && ntid <= HBRDG3) || (ntid >= VBRDG0 && ntid <= VBRDG3);
            if (ntid >= 0 && isRoad((uint16_t)ntid) && !openDrawbridge) {
                chosen = cand[i];
                break;
            }
        }

        if (chosen < 0) {
            s.frame = 0;
            return;
        }

        s.frame = frameFor4DirTurn(baseDir, chosen);
        s.dir = chosen;
    }

    if (s.dir >= 0 && s.dir < 4) {
        s.x += (int16_t)(kDir4X[s.dir] * 4);
        s.y += (int16_t)(kDir4Y[s.dir] * 4);
    }

    if (spriteNotInBounds(s)) {
        s.frame = 0;
    }
}

void MicropolisEngine::doCopterSprite(SimSprite& s) {
    s.step = (s.step + 1) & 3; // Rotor spin phase
    if (s.soundCount > 0) s.soundCount--;

    if (s.control < 0) {
        if (s.count > 0) s.count--;

        if (s.count == 0) {
            // Return to origin or exit edge
            s.destX = s.origX;
            s.destY = s.origY;
            if (getSpriteDistance(s.x, s.y, s.origX, s.origY) < 32) {
                s.frame = 0;
                return;
            }
        } else if (getSpriteDistance(s.x, s.y, s.destX, s.destY) < 32) {
            // Look for highest traffic density hotspot to patrol
            uint8_t maxTrf = 0;
            int16_t bestX = (int16_t)(simRandom(WORLD_X - 16) + 8) * 16 + 8;
            int16_t bestY = (int16_t)(simRandom(WORLD_Y - 16) + 8) * 16 + 8;
            for (int ty = 0; ty < WORLD_Y_2; ty += 2) {
                for (int tx = 0; tx < WORLD_X_2; tx += 2) {
                    uint8_t t = trafficDensityMap[ty][tx];
                    if (t > maxTrf) {
                        maxTrf = t;
                        bestX = (int16_t)(tx * 32 + 16);
                        bestY = (int16_t)(ty * 32 + 16);
                    }
                }
            }
            s.destX = bestX;
            s.destY = bestY;
        }

        if ((spriteCycle & 3) == 0) {
            int16_t desired = getSpriteDir(s.x, s.y, s.destX, s.destY);
            s.frame = (uint8_t)turnTo((int16_t)s.frame, desired);
        }
    }

    uint8_t f = (s.frame >= 1 && s.frame <= 8) ? s.frame : 1;
    s.x += (int16_t)(kDir8X[f] * 4);
    s.y += (int16_t)(kDir8Y[f] * 4);

    if (spriteNotInBounds(s)) {
        s.frame = 0;
    }
}

void MicropolisEngine::doAirplaneSprite(SimSprite& s) {
    uint8_t f = s.frame;

    // Takeoff sequence: frames 11 -> 10 -> 9 -> 3 (East cruise)
    if (f > 8) {
        if ((spriteCycle % 5) == 0) {
            f--;
            if (f == 8) f = 3; // Level out heading East
            s.frame = f;
        }
        s.x += 6;
    } else {
        if ((spriteCycle % 5) == 0) {
            int16_t d = getSpriteDir(s.x, s.y, s.destX, s.destY);
            f = (uint8_t)turnTo((int16_t)f, d);
            s.frame = f;
        }
        if (getSpriteDistance(s.x, s.y, s.destX, s.destY) < 48) {
            // Head toward a map edge to depart
            s.destX = (s.x < WORLD_W_PX / 2) ? (WORLD_W_PX + 32) : -32;
            s.destY = (int16_t)(simRandom(WORLD_Y - 12) + 6) * 16 + 8;
        }
        s.x += (int16_t)(kDir8X[f] * 6);
        s.y += (int16_t)(kDir8Y[f] * 6);
    }

    // Mid-air collision check with helicopter
    SimSprite* copter = getSprite(SPRITE_HELICOPTER);
    if (copter && checkSpriteCollision(s, *copter)) {
        explodeSprite(*copter);
        explodeSprite(s);
        return;
    }

    if (spriteNotInBounds(s)) {
        s.frame = 0;
    }
}

void MicropolisEngine::doShipSprite(SimSprite& s) {
    s.step = (s.step + 1) & 3; // Wake animation phase
    tryOpenBridge(s);

    // Move 2 px per tick in current 8-direction heading
    int16_t f = (s.frame >= 1 && s.frame <= 8) ? (int16_t)s.frame : 5;

    // Check navigable water ahead every 4 steps
    if ((spriteCycle & 3) == 0) {
        int16_t aheadX = (int16_t)(s.x + kDir8X[f] * 16);
        int16_t aheadY = (int16_t)(s.y + kDir8Y[f] * 16);
        int16_t aheadTid = getSpriteChar(aheadX, aheadY);

        if (aheadTid < 0) {
            // Exited map edge
            s.frame = 0;
            return;
        }

        if (!isShipNavigable((uint16_t)aheadTid)) {
            // Try steering slightly left/right to follow meandering river
            static const int8_t turnOffsets[6] = { 1, -1, 2, -2, 3, -3 };
            int16_t foundDir = 0;
            for (int i = 0; i < 6; i++) {
                int16_t cand = (int16_t)(((f - 1 + turnOffsets[i] + 8) & 7) + 1);
                int16_t cx = (int16_t)(s.x + kDir8X[cand] * 16);
                int16_t cy = (int16_t)(s.y + kDir8Y[cand] * 16);
                int16_t ctid = getSpriteChar(cx, cy);
                if (ctid >= 0 && isShipNavigable((uint16_t)ctid)) {
                    foundDir = cand;
                    break;
                }
            }

            if (foundDir > 0) {
                s.newDir = foundDir;
            } else {
                // Reverse course if trapped
                s.newDir = (int16_t)(((f - 1 + 4) & 7) + 1);
            }
        } else {
            s.newDir = f;
        }

        f = turnTo(f, s.newDir);
        s.frame = (uint8_t)f;
        s.dir = f;
    }

    s.x += (int16_t)(kDir8X[f] * 2);
    s.y += (int16_t)(kDir8Y[f] * 2);

    if (spriteNotInBounds(s)) {
        s.frame = 0;
    }
}

void MicropolisEngine::doMonsterSprite(SimSprite& s) {
    // Monster walks in 4 directions (0:N, 1:E, 2:S, 3:W), 3 walk frames each (1..12)
    // plus 4 roar/pause frames (13..16)
    s.step = (s.step + 1) % 4;
    if (s.count > 0) s.count--;

    if (s.count == 0 && s.flag == 0) {
        // Done rampaging: return to spawn water
        s.flag = 1;
        s.destX = s.origX;
        s.destY = s.origY;
    }

    if ((spriteCycle & 7) == 0) {
        int16_t dx = s.destX - s.x;
        int16_t dy = s.destY - s.y;
        if (abs16(dx) > abs16(dy)) {
            s.dir = (dx >= 0) ? 1 : 3; // E or W
        } else {
            s.dir = (dy >= 0) ? 2 : 0; // S or N
        }

        // If reached target while rampaging, pick a new city destination
        if (s.flag == 0 && getSpriteDistance(s.x, s.y, s.destX, s.destY) < 40) {
            s.destX = (int16_t)(simRandom(WORLD_X - 20) + 10) * 16 + 8;
            s.destY = (int16_t)(simRandom(WORLD_Y - 20) + 10) * 16 + 8;
        }
    }

    // Move 3 px per step during walking frames
    if (s.step < 3) {
        s.x += (int16_t)(kDir4X[s.dir & 3] * 3);
        s.y += (int16_t)(kDir4Y[s.dir & 3] * 3);
        s.frame = (uint8_t)(1 + (s.dir & 3) * 3 + s.step);
    } else {
        // Brief stomp/roar frame (13..16)
        s.frame = (uint8_t)(13 + (s.dir & 3));
    }

    // Destroy tile underneath monster's feet
    if ((spriteCycle & 3) == 0) {
        destroyMapTile(s.x, s.y);
    }

    // Collide with vehicles
    for (int i = 0; i < MAX_SPRITES; i++) {
        SimSprite& other = sprites[i];
        if (&other == &s || other.frame == 0) continue;
        if (other.type == SPRITE_TRAIN || other.type == SPRITE_BUS ||
            other.type == SPRITE_SHIP || other.type == SPRITE_HELICOPTER ||
            other.type == SPRITE_AIRPLANE) {
            if (checkSpriteCollision(s, other)) {
                explodeSprite(other);
            }
        }
    }

    // If returning to water and back in water (or out of bounds), vanish
    if (s.flag != 0) {
        int16_t tid = getSpriteChar(s.x, s.y);
        if (tid < 0 || (isWater((uint16_t)tid) && getSpriteDistance(s.x, s.y, s.origX, s.origY) < 48)) {
            s.frame = 0;
            return;
        }
    }

    if (spriteNotInBounds(s)) {
        s.frame = 0;
    }
}

void MicropolisEngine::doTornadoSprite(SimSprite& s) {
    // Spin 1 -> 2 -> 3 -> 1
    s.frame = (uint8_t)((s.frame % 3) + 1);
    if (s.count > 0) s.count--;

    if (s.count == 0) {
        s.frame = 0;
        return;
    }

    // Chaotic wandering drift
    if (simRandom(6) == 0) {
        int16_t delta = (int16_t)simRandom(3) - 1; // -1, 0, +1
        s.dir = (int16_t)(((s.dir - 1 + delta + 8) & 7) + 1);
    }

    int16_t d = (s.dir >= 1 && s.dir <= 8) ? s.dir : 1;
    s.x += (int16_t)(kDir8X[d] * 3 + (int16_t)simRandom(3) - 1);
    s.y += (int16_t)(kDir8Y[d] * 3 + (int16_t)simRandom(3) - 1);

    // Destroy tiles along funnel path
    if ((spriteCycle & 1) == 0) {
        destroyMapTile(s.x, s.y);
    }

    // Destroy any vehicle caught in the tornado
    for (int i = 0; i < MAX_SPRITES; i++) {
        SimSprite& other = sprites[i];
        if (&other == &s || other.frame == 0) continue;
        if (other.type == SPRITE_TRAIN || other.type == SPRITE_BUS ||
            other.type == SPRITE_SHIP || other.type == SPRITE_HELICOPTER ||
            other.type == SPRITE_AIRPLANE) {
            if (checkSpriteCollision(s, other)) {
                explodeSprite(other);
            }
        }
    }

    if (spriteNotInBounds(s)) {
        s.frame = 0;
    }
}

void MicropolisEngine::doExplosionSprite(SimSprite& s) {
    s.step++;
    if (s.frame == 1 && s.step == 1) {
        // Ignite surrounding burnable tiles on initial blast
        int16_t tx = s.x >> 4;
        int16_t ty = s.y >> 4;
        startFire(tx, ty);
        if (simRandom(2) == 0) startFire(tx + 1, ty);
        if (simRandom(2) == 0) startFire(tx - 1, ty);
        if (simRandom(2) == 0) startFire(tx, ty + 1);
        if (simRandom(2) == 0) startFire(tx, ty - 1);
    }

    if ((s.step & 1) == 0) {
        s.frame++;
        if (s.frame > 6) {
            s.frame = 0;
        }
    }
}

// -----------------------------------------------------------------------------
// Main Sprite Step Loop (Called periodically from main loop)
// -----------------------------------------------------------------------------
void MicropolisEngine::moveObjects() {
    spriteCycle++;

    for (int i = 0; i < MAX_SPRITES; i++) {
        SimSprite& s = sprites[i];
        if (s.frame == 0) continue;

        switch (s.type) {
            case SPRITE_TRAIN:      doTrainSprite(s);     break;
            case SPRITE_HELICOPTER: doCopterSprite(s);    break;
            case SPRITE_AIRPLANE:   doAirplaneSprite(s);  break;
            case SPRITE_SHIP:       doShipSprite(s);      break;
            case SPRITE_MONSTER:    doMonsterSprite(s);   break;
            case SPRITE_TORNADO:    doTornadoSprite(s);   break;
            case SPRITE_EXPLOSION:  doExplosionSprite(s); break;
            case SPRITE_BUS:        doBusSprite(s);       break;
            default:                s.frame = 0;          break;
        }
    }

    // Close drawbridges automatically when no ship is nearby
    if (hasOpenBridge && (spriteCycle & 7) == 0) {
        SimSprite* ship = getSprite(SPRITE_SHIP);
        int16_t shipTx = ship ? (int16_t)((ship->x + ship->xHot) >> 4) : -100;
        int16_t shipTy = ship ? (int16_t)((ship->y + ship->yHot) >> 4) : -100;
        bool stillOpen = false;

        for (int y = 0; y < WORLD_Y; y++) {
            for (int x = 0; x < WORLD_X; x++) {
                uint16_t tid = map[y][x] & TILE_MASK;
                if ((tid >= HBRDG0 && tid <= HBRDG3) || (tid >= VBRDG0 && tid <= VBRDG3)) {
                    if (abs16((int16_t)x - shipTx) > 3 || abs16((int16_t)y - shipTy) > 3) {
                        if (tid >= HBRDG0 && tid <= HBRDG3) {
                            map[y][x] = (tid == HBRDG0) ? (HBRIDGE | BULLBIT) : (uint16_t)((tid - 1) | BULLBIT);
                            if (tid > HBRDG0) stillOpen = true;
                        } else {
                            map[y][x] = (tid == VBRDG0) ? (VBRIDGE | BULLBIT) : (uint16_t)((tid - 1) | BULLBIT);
                            if (tid > VBRDG0) stillOpen = true;
                        }
                    } else {
                        stillOpen = true;
                    }
                }
            }
        }
        hasOpenBridge = stillOpen;
    }
}
