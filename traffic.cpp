#include "micropolis_engine.h"

// =============================================================================
// Micropolis Traffic Map & Simulation Subsystem (Ported from traffic.cpp)
// Implements half-resolution trafficDensityMap (60 x 50), perimeter road search,
// commuter pathfinding (makeTraffic), traffic density decay (decTrafficMap),
// and animated low/high traffic road tile updates (doRoad).
// =============================================================================

static constexpr int MAX_TRAFFIC_DISTANCE = 30;
static constexpr uint8_t MAX_TRAFFIC_DENSITY = 240;

static inline bool roadTest(uint16_t raw) {
    return isRoad(raw) || isRail(raw);
}

bool MicropolisEngine::findPerimeterRoad(int16_t& x, int16_t& y) const {
    static const int8_t PerimX[12] = { -1,  0,  1,  2,  2,  2,  1,  0, -1, -2, -2, -2 };
    static const int8_t PerimY[12] = { -2, -2, -2, -1,  0,  1,  2,  2,  2,  1,  0, -1 };

    for (int z = 0; z < 12; z++) {
        int16_t tx = x + PerimX[z];
        int16_t ty = y + PerimY[z];
        if (tx >= 0 && tx < WORLD_X && ty >= 0 && ty < WORLD_Y) {
            if (roadTest(map[ty][tx])) {
                x = tx;
                y = ty;
                return true;
            }
        }
    }
    return false;
}

bool MicropolisEngine::driveDone(int16_t x, int16_t y, ZoneType source) const {
    static const int8_t dx[4] = {  0,  1,  0, -1 };
    static const int8_t dy[4] = { -1,  0,  1,  0 };

    for (int d = 0; d < 4; d++) {
        int16_t nx = x + dx[d];
        int16_t ny = y + dy[d];
        if (nx < 0 || nx >= WORLD_X || ny < 0 || ny >= WORLD_Y) continue;

        uint16_t raw = map[ny][nx];
        uint16_t tid = raw & TILE_MASK;

        switch (source) {
            case ZT_RESIDENTIAL:
                if (isCommercial(raw) || isIndustrial(raw) ||
                    (tid >= PORTBASE && tid <= LASTPORT) ||
                    (tid >= AIRPORTBASE && tid < AIRPORTBASE + 36)) {
                    return true;
                }
                break;
            case ZT_COMMERCIAL:
                if (isResidential(raw) || isIndustrial(raw) ||
                    (tid >= PORTBASE && tid <= LASTPORT) ||
                    (tid >= AIRPORTBASE && tid < AIRPORTBASE + 36)) {
                    return true;
                }
                break;
            case ZT_INDUSTRIAL:
                if (isResidential(raw) || isCommercial(raw) ||
                    (tid >= PORTBASE && tid <= LASTPORT)) {
                    return true;
                }
                break;
        }
    }
    return false;
}

bool MicropolisEngine::tryGo(int16_t& curX, int16_t& curY, int& lastDir) {
    static const int8_t dx[4] = {  0,  1,  0, -1 };
    static const int8_t dy[4] = { -1,  0,  1,  0 };

    int rdir = (int)simRandom(4);
    for (int i = 0; i < 4; i++) {
        int dir = (rdir + i) & 3;
        if (lastDir < 4 && dir == ((lastDir + 2) & 3)) {
            continue; // Avoid immediate U-turn
        }

        int16_t nx = curX + dx[dir];
        int16_t ny = curY + dy[dir];
        if (nx >= 0 && nx < WORLD_X && ny >= 0 && ny < WORLD_Y) {
            if (roadTest(map[ny][nx])) {
                curX = nx;
                curY = ny;
                lastDir = dir;
                return true;
            }
        }
    }
    return false;
}

bool MicropolisEngine::tryDrive(int16_t startX, int16_t startY, ZoneType source,
                                int16_t* stackX, int16_t* stackY, int& stackLen) {
    int16_t curX = startX;
    int16_t curY = startY;
    int lastDir = 5;

    stackLen = 0;
    stackX[stackLen] = curX;
    stackY[stackLen] = curY;
    stackLen++;

    for (int z = 0; z < MAX_TRAFFIC_DISTANCE; z++) {
        if (tryGo(curX, curY, lastDir)) {
            if (stackLen < MAX_TRAFFIC_DISTANCE + 2) {
                stackX[stackLen] = curX;
                stackY[stackLen] = curY;
                stackLen++;
            }
            if (driveDone(curX, curY, source)) {
                return true;
            }
        } else {
            // Single-tile road directly bordering both source and destination
            if (z == 0 && driveDone(curX, curY, source)) {
                return true;
            }
            if (stackLen > 1) {
                stackLen--;
                curX = stackX[stackLen - 1];
                curY = stackY[stackLen - 1];
                lastDir = 5;
                z += 3; // Dead-end backtrack penalty
            } else {
                return false;
            }
        }
    }
    return false;
}

void MicropolisEngine::addToTrafficDensityMap(const int16_t* stackX, const int16_t* stackY, int stackLen) {
    for (int i = 0; i < stackLen; i++) {
        int16_t px = stackX[i];
        int16_t py = stackY[i];
        if (px < 0 || px >= WORLD_X || py < 0 || py >= WORLD_Y) continue;

        // Only roads accumulate road traffic density (rail relieves congestion)
        if (!isRoad(map[py][px])) continue;

        int tx = px >> 1;
        int ty = py >> 1;
        uint16_t val = (uint16_t)trafficDensityMap[ty][tx] + 50;
        if (val > MAX_TRAFFIC_DENSITY) {
            val = MAX_TRAFFIC_DENSITY;
            int sx = px >> 3;
            int sy = py >> 3;
            if (pollutionMem[sy][sx] <= 253) {
                pollutionMem[sy][sx] += 2;
            }
        }
        trafficDensityMap[ty][tx] = (uint8_t)val;
    }
}

int MicropolisEngine::makeTraffic(int16_t x, int16_t y, ZoneType source) {
    if (x < 0 || x >= WORLD_X || y < 0 || y >= WORLD_Y) return -1;

    int16_t roadX = x;
    int16_t roadY = y;
    if (!findPerimeterRoad(roadX, roadY)) {
        return -1; // No road/rail on zone perimeter
    }

    int16_t stackX[MAX_TRAFFIC_DISTANCE + 2];
    int16_t stackY[MAX_TRAFFIC_DISTANCE + 2];
    int stackLen = 0;

    if (tryDrive(roadX, roadY, source, stackX, stackY, stackLen)) {
        addToTrafficDensityMap(stackX, stackY, stackLen);
        return 1; // Reached destination
    }
    return 0; // Could not reach destination
}

void MicropolisEngine::decTrafficMap() {
    uint32_t sum = 0;
    uint32_t count = 0;

    for (int y = 0; y < WORLD_Y_2; y++) {
        for (int x = 0; x < WORLD_X_2; x++) {
            uint8_t z = trafficDensityMap[y][x];
            if (z > 0) {
                if (z > 24) {
                    z = (z > 200) ? (uint8_t)(z - 34) : (uint8_t)(z - 24);
                } else {
                    z = 0;
                }
                trafficDensityMap[y][x] = z;
                if (z > 0) {
                    sum += z;
                    count++;
                }
            }
        }
    }

    stats.trafficAverage = (count > 0) ? (int16_t)(sum / count) : 0;
}

void MicropolisEngine::doRoad(int16_t x, int16_t y) {
    uint16_t raw = map[y][x];
    uint16_t tid = raw & TILE_MASK;

    // Canonical Micropolis road deterioration when underfunded (roadEffect < 30)
    if (roadEffect < 30 && simRandom(512) == 0 && (raw & CONDBIT) == 0) {
        if (roadEffect < (int16_t)simRandom(32)) {
            if (isWaterBridge(raw)) {
                map[y][x] = RIVER;
            } else {
                map[y][x] = (uint16_t)(RUBBLE + simRandom(4)) | BULLBIT;
            }
            fixAdjacentConnections(x, y);
            return;
        }
    }

    uint16_t baseOff = 0;
    if (tid >= ROADS && tid <= INTERSECTION) {
        baseOff = tid - ROADBASE;
    } else if (tid >= LTRFBASE && tid <= LASTROAD && tid != BRWV) {
        uint16_t off = (tid - ROADBASE) & 15;
        if (off < 2 || off > 12) return;
        baseOff = off;
    } else {
        return; // Preserve bridges & crossings
    }

    uint8_t tden = trafficDensityMap[y >> 1][x >> 1];
    uint16_t flags = raw & (uint16_t)(ALLBITS & ~ANIMBIT);

    if (tden < 64) {
        map[y][x] = (uint16_t)(ROADBASE + baseOff) | flags;
    } else if (tden < 128) {
        uint16_t frame = (tid >= LTRFBASE && tid < HTRFBASE)
                         ? (uint16_t)((tid - LTRFBASE) >> 4)
                         : (uint16_t)simRandom(4);
        map[y][x] = (uint16_t)(LTRFBASE + (frame * 16) + baseOff) | flags | ANIMBIT;
    } else {
        uint16_t frame = (tid >= HTRFBASE && tid <= LASTROAD)
                         ? (uint16_t)((tid - HTRFBASE) >> 4)
                         : (uint16_t)simRandom(4);
        map[y][x] = (uint16_t)(HTRFBASE + (frame * 16) + baseOff) | flags | ANIMBIT;
    }
}

void MicropolisEngine::doRail(int16_t x, int16_t y) {
    uint16_t raw = map[y][x];
    // Canonical Micropolis rail deterioration when underfunded (roadEffect < 30)
    if (roadEffect < 30 && simRandom(512) == 0 && (raw & CONDBIT) == 0) {
        if (roadEffect < (int16_t)simRandom(32)) {
            if (isWaterBridge(raw)) {
                map[y][x] = RIVER;
            } else {
                map[y][x] = (uint16_t)(RUBBLE + simRandom(4)) | BULLBIT;
            }
            fixAdjacentConnections(x, y);
        }
    }
}
