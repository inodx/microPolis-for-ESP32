#include "micropolis_engine.h"
#include <stdlib.h>

#ifdef ARDUINO
#include <Arduino.h>
#endif

// =============================================================================
// MicropolisEngine Implementation (Compatible with MapTileCharacters)
// =============================================================================

MicropolisEngine::MicropolisEngine() : messageCallback(nullptr) {
    reset();
}

MicropolisEngine::~MicropolisEngine() {
}

void MicropolisEngine::seedRandom(uint32_t seed) {
    // Mix 32-bit seed into full 64-bit state and warm up LCG
    prngSeed = ((uint64_t)seed << 32) ^ (uint64_t)seed ^ 0x9E3779B97F4A7C15ULL;
    prngSeed = prngSeed * 6364136223846793005ULL + 1442695040888963407ULL;
}

uint32_t MicropolisEngine::simRandom(uint32_t max) {
    if (max == 0) return 0;
    // 64-bit LCG (MMIX constants) using upper 32 bits to avoid low-bit periodicity
    prngSeed = prngSeed * 6364136223846793005ULL + 1442695040888963407ULL;
    uint32_t r = (uint32_t)(prngSeed >> 32);
    return (uint32_t)(((uint64_t)r * (uint64_t)max) >> 32);
}

int16_t MicropolisEngine::simRandom16Signed() {
    prngSeed = prngSeed * 6364136223846793005ULL + 1442695040888963407ULL;
    return (int16_t)(uint16_t)(prngSeed >> 48);
}

void MicropolisEngine::reset() {
    memset(map, 0, sizeof(map));
    memset(trafficDensityMap, 0, sizeof(trafficDensityMap));
    memset(pollutionDensityMap, 0, sizeof(pollutionDensityMap));
    memset(crimeRateMap, 0, sizeof(crimeRateMap));
    memset(landValueMem, 128, sizeof(landValueMem));
    memset(popDensityMem, 0, sizeof(popDensityMem));
    memset(fireStMap, 0, sizeof(fireStMap));
    memset(policeMap, 0, sizeof(policeMap));
    memset(rateOGMem, 0, sizeof(rateOGMem));
    memset(comRateMap, 0, sizeof(comRateMap));
    resZonePop = 0;
    indZonePop = 0;
    comZonePop = 0;
    hospitalPop = 0;
    churchPop = 0;
    stadiumPop = 0;
    seaportPop = 0;
    airportPop = 0;
    scanResPop = 0;
    scanComPop = 0;
    scanIndPop = 0;
    scanResZonePop = 0;
    scanComZonePop = 0;
    scanIndZonePop = 0;
    scanHospitalPop = 0;
    scanChurchPop = 0;
    scanStadiumPop = 0;
    scanSeaportPop = 0;
    scanAirportPop = 0;
    needHospital = 0;
    needChurch = 0;
    cityCenterX = WORLD_X / 2;
    cityCenterY = WORLD_Y / 2;
    roadTotal = 0;
    railTotal = 0;
    fireStationPop = 0;
    policeStationPop = 0;
    firePop = 0;
    poweredZoneCount = 0;
    unpoweredZoneCount = 0;
    scanRoadTotal = 0;
    scanRailTotal = 0;
    scanFireStationPop = 0;
    scanPoliceStationPop = 0;
    scanFirePop = 0;
    scanPoweredZoneCount = 0;
    scanUnpoweredZoneCount = 0;
    pollutionAverage = 0;
    pollutionMaxX = -1;
    pollutionMaxY = -1;
    crimeAverage = 0;
    crimeMaxX = -1;
    crimeMaxY = -1;
    landValueAverage = 128;
    cityPopLast = 0;
    categoryLast = 0;
    prevPowerShortage = false;
    taxFund = 0;
    roadFund = 0;
    fireFund = 0;
    policeFund = 0;
    roadSpend = 0;
    fireSpend = 0;
    policeSpend = 0;
    roadEffect = 32;
    fireEffect = 1000;
    policeEffect = 1000;
    autoBudget = true;
    budgetPending = false;

    memset(resHis, 0, sizeof(resHis));
    memset(comHis, 0, sizeof(comHis));
    memset(indHis, 0, sizeof(indHis));
    memset(crimeHis, 0, sizeof(crimeHis));
    memset(pollutionHis, 0, sizeof(pollutionHis));
    for (int i = 0; i < HISTORY_LEN; i++) {
        moneyHis[i] = 128;
    }
    memset(miscHis, 0, sizeof(miscHis));
    miscHis[1]  = 4;    // External market default
    miscHis[52] = 1;    // autoBulldoze
    miscHis[53] = 1;    // autoBudget
    miscHis[54] = 1;    // autoGo
    miscHis[55] = 1;    // userSoundOn
    miscHis[56] = 7;    // cityTax
    miscHis[57] = 2;    // simSpeed (normal)

    stats.totalFunds = 20000;
    stats.totalPop = 0;
    stats.resPop = 0;
    stats.comPop = 0;
    stats.indPop = 0;

    stats.resValve = 0;
    stats.comValve = 0;
    stats.indValve = 0;

    stats.cityTax = 7;
    stats.roadPercent = 100;
    stats.policePercent = 100;
    stats.firePercent = 100;

    stats.cityTime = 0;
    stats.year = 1900;
    stats.month = 0;

    stats.cityScore = 500;
    stats.cityClass = 0;

    stats.powerPlantsCoal = 0;
    stats.powerPlantsNuclear = 0;
    stats.powerShortage = false;
    stats.trafficAverage = 0;

    simSpeed = 2;
    seedRandom(12345);
    stepPhase = 0;
    powerPlantCount = 0;
    clearSprites();
    clearUndo();
}

void MicropolisEngine::initNewCity(uint32_t seed) {
    reset();
    seedRandom(seed);
    generateTerrain(seed);
    doPollutionScan();
    updatePopDensity();
    updateLandValueAndComRate();
    doPowerScan();
    doCrimeScan();
    updateValves();
    sendMessage(MESSAGE_STARTED_NEW_CITY);
}

void MicropolisEngine::setTaxRate(int16_t taxRate) {
    if (taxRate < 0) taxRate = 0;
    if (taxRate > 20) taxRate = 20;
    stats.cityTax = taxRate;
    previewBudget();
}

void MicropolisEngine::setBudget(int16_t road, int16_t police, int16_t fire) {
    stats.roadPercent = (road < 0) ? 0 : (road > 100 ? 100 : road);
    stats.policePercent = (police < 0) ? 0 : (police > 100 ? 100 : police);
    stats.firePercent = (fire < 0) ? 0 : (fire > 100 ? 100 : fire);
    previewBudget();
}

void MicropolisEngine::setAutoBudget(bool enabled) {
    autoBudget = enabled;
    miscHis[53] = enabled ? 1 : 0;
    if (enabled && budgetPending) {
        commitPendingBudget();
    }
}

BudgetSummary MicropolisEngine::getBudgetSummary() const {
    BudgetSummary b;
    b.taxFund = taxFund;
    b.roadFund = roadFund;
    b.fireFund = fireFund;
    b.policeFund = policeFund;
    b.roadSpend = roadSpend;
    b.fireSpend = fireSpend;
    b.policeSpend = policeSpend;
    b.cashFlow = taxFund - (roadSpend + fireSpend + policeSpend);
    b.roadEffect = roadEffect;
    b.fireEffect = fireEffect;
    b.policeEffect = policeEffect;
    b.autoBudget = autoBudget;
    b.budgetPending = budgetPending;
    return b;
}

void MicropolisEngine::previewBudget() {
    computeTaxAndFunds();
    doBudgetNow(true);
}

void MicropolisEngine::commitPendingBudget() {
    if (!budgetPending) return;
    computeTaxAndFunds();
    doBudgetNow(false);
}

void MicropolisEngine::setSimSpeed(int16_t speed) {
    if (speed < 0) speed = 0;
    if (speed > 3) speed = 3;
    simSpeed = speed;
}

// -----------------------------------------------------------------------------
// Procedural Terrain Generator (River, Island, Woods)
// -----------------------------------------------------------------------------
void MicropolisEngine::generateTerrain(uint32_t seed) {
    seedRandom(seed);

    // 1. Initialize all land with Dirt and Bull/Cond flags
    for (int y = 0; y < WORLD_Y; y++) {
        for (int x = 0; x < WORLD_X; x++) {
            map[y][x] = DIRT | BULLBIT;
        }
    }

    // 2. Generate River running from North/South across the map
    int riverX = WORLD_X / 3 + simRandom(WORLD_X / 3);
    for (int y = 0; y < WORLD_Y; y++) {
        // Meander slightly
        riverX += (int)simRandom(3) - 1;
        if (riverX < 10) riverX = 10;
        if (riverX > WORLD_X - 15) riverX = WORLD_X - 15;

        int width = 3 + simRandom(2);
        for (int w = -width; w <= width; w++) {
            int rx = riverX + w;
            if (rx >= 0 && rx < WORLD_X) {
                map[y][rx] = RIVER;
            }
        }
    }

    // 3. Scatter Forest clusters (Woods)
    int forestPatches = 30 + simRandom(20);
    for (int p = 0; p < forestPatches; p++) {
        int cx = simRandom(WORLD_X);
        int cy = simRandom(WORLD_Y);
        int radius = 3 + simRandom(5);

        for (int dy = -radius; dy <= radius; dy++) {
            for (int dx = -radius; dx <= radius; dx++) {
                int nx = cx + dx;
                int ny = cy + dy;
                if (nx >= 0 && nx < WORLD_X && ny >= 0 && ny < WORLD_Y) {
                    if ((dx * dx + dy * dy) <= (radius * radius)) {
                        // Place trees only on dirt (TREEBASE..WOODS = 21..37, excluding park tiles 40..43)
                        if ((map[ny][nx] & TILE_MASK) == DIRT) {
                            uint16_t treeTile = TREEBASE + simRandom(WOODS - TREEBASE + 1);
                            map[ny][nx] = treeTile | BULLBIT | BURNBIT;
                        }
                    }
                }
            }
        }
    }
}

// -----------------------------------------------------------------------------
// Power Grid Propagation (BFS Flood Fill)
// -----------------------------------------------------------------------------
void MicropolisEngine::doPowerScan() {
    // Clear PWRBIT from all tiles
    for (int y = 0; y < WORLD_Y; y++) {
        for (int x = 0; x < WORLD_X; x++) {
            map[y][x] &= ~PWRBIT;
        }
    }

    stats.powerPlantsCoal = 0;
    stats.powerPlantsNuclear = 0;
    powerPlantCount = 0;

    // Simple BFS Queue located on BSS/Heap to prevent ESP32 stack overflow
    static int16_t queueX[1024];
    static int16_t queueY[1024];
    int qHead = 0;
    int qTail = 0;

    auto pushQueue = [&](int16_t x, int16_t y) {
        if ((qTail + 1) % 1024 != qHead) {
            queueX[qTail] = x;
            queueY[qTail] = y;
            qTail = (qTail + 1) % 1024;
        }
    };

    // Locate all power plants
    for (int y = 0; y < WORLD_Y; y++) {
        for (int x = 0; x < WORLD_X; x++) {
            uint16_t tileId = map[y][x] & TILE_MASK;
            if (map[y][x] & ZONEBIT) {
                if (tileId == POWERPLANT || tileId == COALBASE) {
                    stats.powerPlantsCoal++;
                    // Energize plant footprint (4x4) and seed queue
                    for (int dy = -1; dy <= 2; dy++) {
                        for (int dx = -1; dx <= 2; dx++) {
                            int nx = x + dx;
                            int ny = y + dy;
                            if (nx >= 0 && nx < WORLD_X && ny >= 0 && ny < WORLD_Y) {
                                map[ny][nx] |= PWRBIT;
                                pushQueue(nx, ny);
                            }
                        }
                    }
                } else if (tileId == NUCLEAR || tileId == NUCLEARBASE) {
                    stats.powerPlantsNuclear++;
                    for (int dy = -1; dy <= 2; dy++) {
                        for (int dx = -1; dx <= 2; dx++) {
                            int nx = x + dx;
                            int ny = y + dy;
                            if (nx >= 0 && nx < WORLD_X && ny >= 0 && ny < WORLD_Y) {
                                map[ny][nx] |= PWRBIT;
                                pushQueue(nx, ny);
                            }
                        }
                    }
                }
            }
        }
    }

    // Canonical Micropolis power capacity (s_power.c): Coal = 700, Nuclear = 2000
    int32_t maxPower = (int32_t)stats.powerPlantsCoal * 700 +
                       (int32_t)stats.powerPlantsNuclear * 2000;
    int32_t numPower = 0;
    stats.powerShortage = false;

    // BFS Flood Fill along CONDBIT up to maxPower conductive tiles
    static const int8_t dxs[4] = { 1, -1, 0, 0 };
    static const int8_t dys[4] = { 0, 0, 1, -1 };

    while (qHead != qTail) {
        int16_t cx = queueX[qHead];
        int16_t cy = queueY[qHead];
        qHead = (qHead + 1) % 1024;

        for (int i = 0; i < 4; i++) {
            int16_t nx = cx + dxs[i];
            int16_t ny = cy + dys[i];

            if (nx >= 0 && nx < WORLD_X && ny >= 0 && ny < WORLD_Y) {
                uint16_t t = map[ny][nx];
                if ((t & CONDBIT) && !(t & PWRBIT)) {
                    if (numPower >= maxPower) {
                        stats.powerShortage = true;
                        qHead = qTail; // Stop grid expansion: remaining zones stay unpowered
                        break;
                    }
                    map[ny][nx] |= PWRBIT;
                    numPower++;
                    pushQueue(nx, ny);
                }
            }
        }
    }

    if (stats.powerShortage && !prevPowerShortage) {
        sendMessage(MESSAGE_NOT_ENOUGH_POWER, -1, -1, false, true);
    }
    prevPowerShortage = stats.powerShortage;
}

// -----------------------------------------------------------------------------
// RCI Demand Valve Calculation (Canonical Micropolis setValves)
// -----------------------------------------------------------------------------
void MicropolisEngine::updateValves() {
    static const int16_t kTaxTable[21] = {
         200,  150,  120,  100,   80,   50,   30,    0,  -10,  -40,
        -100, -150, -200, -250, -300, -350, -400, -450, -500, -550, -600
    };
    static const float kExtMarketParamTable[3] = { 1.2f, 1.1f, 0.98f };

    // Shared normalized residential population (0..5/zone), tax, and labor factors
    float normResPop = (float)stats.resPop / 8.0f;
    int32_t employmentPop = stats.comPop + stats.indPop;
    int gameLevel = miscHis[15];
    if (gameLevel < 0) gameLevel = 0;
    if (gameLevel > 2) gameLevel = 2;

    int taxIdx = stats.cityTax + gameLevel;
    if (taxIdx < 0) taxIdx = 0;
    if (taxIdx > 20) taxIdx = 20;
    int16_t taxMod = kTaxTable[taxIdx];

    float employment = 1.0f;
    if (normResPop > 0.0f) {
        employment = (float)employmentPop / normResPop;
    }

    float laborBase = 1.0f;
    if (employmentPop > 0) {
        laborBase = normResPop / (float)employmentPop;
        if (laborBase > 1.3f) laborBase = 1.3f;
        if (laborBase < 0.0f) laborBase = 0.0f;
    }

    // 1. Residential Valve (Canonical Micropolis setValves: [-2000..+2000])
    float migration = normResPop * (employment - 1.0f);
    float births = normResPop * 0.02f;
    float projectedResPop = normResPop + migration + births;
    if (projectedResPop < 0.0f) projectedResPop = 0.0f;

    float resRatio = (normResPop > 0.0f)
                     ? (projectedResPop / normResPop)
                     : 1.3f;
    if (resRatio > 2.0f) resRatio = 2.0f;
    if (resRatio < 0.0f) resRatio = 0.0f;

    int32_t rDelta = (int32_t)((resRatio - 1.0f) * 600.0f) + taxMod;
    int32_t nextResValve = (int32_t)stats.resValve + rDelta;
    if (nextResValve > 2000) nextResValve = 2000;
    if (nextResValve < -2000) nextResValve = -2000;

    // Without a powered stadium, residential growth caps at 0 once resPop > 500
    // (Matches canonical Micropolis message.cpp case 26 & simulate.cpp setValves)
    bool resCap = (stadiumPop == 0 && stats.resPop > 500);
    if (resCap && nextResValve > 0) {
        nextResValve = 0;
    }
    stats.resValve = (int16_t)nextResValve;

    // 2. Commercial Valve (Canonical Micropolis setValves: [-1500..+1500])
    float internalMarket = (normResPop + (float)stats.comPop + (float)stats.indPop) / 3.7f;
    float projectedComPop = internalMarket * laborBase;
    if (projectedComPop < 1.0f) projectedComPop = 1.0f;

    float comRatio = (stats.comPop > 0)
                     ? (projectedComPop / (float)stats.comPop)
                     : ((normResPop > 0.0f || stats.indPop > 0) ? 2.0f : 1.15f);
    if (comRatio > 2.0f) comRatio = 2.0f;
    if (comRatio < 0.0f) comRatio = 0.0f;

    int32_t cDelta = (int32_t)((comRatio - 1.0f) * 600.0f) + taxMod;
    int32_t nextComValve = (int32_t)stats.comValve + cDelta;
    if (nextComValve > 1500) nextComValve = 1500;
    if (nextComValve < -1500) nextComValve = -1500;

    // Without a powered airport, commercial growth caps at 0 once comPop > 100
    bool comCap = (airportPop == 0 && stats.comPop > 100);
    if (comCap && nextComValve > 0) {
        nextComValve = 0;
    }
    stats.comValve = (int16_t)nextComValve;

    // 3. Industrial Valve (Canonical Micropolis setValves: [-1500..+1500])
    float extMarket = (miscHis[1] > 0) ? (float)miscHis[1] : 4.0f;
    float projectedIndPop = (float)stats.indPop * laborBase * kExtMarketParamTable[gameLevel];
    if (projectedIndPop < extMarket + 1.0f) {
        projectedIndPop = extMarket + 1.0f;
    }

    float indRatio = (stats.indPop > 0)
                     ? (projectedIndPop / (float)stats.indPop)
                     : 2.0f;
    if (indRatio > 2.0f) indRatio = 2.0f;
    if (indRatio < 0.0f) indRatio = 0.0f;

    int32_t iDelta = (int32_t)((indRatio - 1.0f) * 600.0f) + taxMod;
    int32_t nextIndValve = (int32_t)stats.indValve + iDelta;
    if (nextIndValve > 1500) nextIndValve = 1500;
    if (nextIndValve < -1500) nextIndValve = -1500;

    // Without a powered seaport, industrial growth caps at 0 once indPop > 70
    bool indCap = (seaportPop == 0 && stats.indPop > 70);
    if (indCap && nextIndValve > 0) {
        nextIndValve = 0;
    }
    stats.indValve = (int16_t)nextIndValve;
}

// -----------------------------------------------------------------------------
// Road Connection Logic & Auto-Connecting Networks (Canonical Micropolis Tables)
// -----------------------------------------------------------------------------
// 4-bit neighbor mask: North(1), East(2), South(4), West(8)
static const uint16_t RoadTable[16] = {
    ROADS,   ROADS2,  ROADS,   ROADS3,
    ROADS2,  ROADS2,  ROADS4,  ROADS8,
    ROADS,   ROADS6,  ROADS,   ROADS7,
    ROADS5,  ROADS10, ROADS9,  INTERSECTION
};

static const uint16_t WireTable[16] = {
    LHPOWER,  LVPOWER,  LHPOWER,  LVPOWER2,
    LVPOWER,  LVPOWER,  LVPOWER3, LVPOWER7,
    LHPOWER,  LVPOWER5, LHPOWER,  LVPOWER6,
    LVPOWER4, LVPOWER9, LVPOWER8, LVPOWER10
};

static const uint16_t RailTable[16] = {
    LHRAIL,  LVRAIL,  LHRAIL,  LVRAIL2,
    LVRAIL,  LVRAIL,  LVRAIL3, LVRAIL7,
    LHRAIL,  LVRAIL5, LHRAIL,  LVRAIL6,
    LVRAIL4, LVRAIL9, LVRAIL8, LVRAIL10
};

static inline uint16_t neutralizeRoad(uint16_t tid) {
    if (tid >= LTRFBASE && tid <= LASTROAD && tid != BRWV) {
        uint16_t off = (tid - ROADBASE) & 15;
        if (off >= 2 && off <= 12) return ROADBASE + off;
    }
    return tid;
}

static inline bool roadConnectsVertical(uint16_t raw) {
    uint16_t tid = neutralizeRoad(raw & TILE_MASK);
    return (tid >= ROADS && tid <= INTERSECTION) ||
           tid == VBRIDGE ||
           tid == VROADPOWER ||
           tid == HRAILROAD;
}

static inline bool roadConnectsHorizontal(uint16_t raw) {
    uint16_t tid = neutralizeRoad(raw & TILE_MASK);
    return (tid >= ROADS && tid <= INTERSECTION) ||
           tid == HBRIDGE ||
           tid == HROADPOWER ||
           tid == VRAILROAD;
}

static inline bool wireConnectsVertical(uint16_t raw) {
    if ((raw & CONDBIT) == 0) return false;
    uint16_t tid = raw & TILE_MASK;
    return tid != HPOWER && tid != VROADPOWER && tid != RAILVPOWERH;
}

static inline bool wireConnectsHorizontal(uint16_t raw) {
    if ((raw & CONDBIT) == 0) return false;
    uint16_t tid = raw & TILE_MASK;
    return tid != VPOWER && tid != HROADPOWER && tid != RAILHPOWERV;
}

static inline bool railConnectsVertical(uint16_t raw) {
    uint16_t tid = raw & TILE_MASK;
    return (tid >= LHRAIL && tid <= LVRAIL10) ||
           tid == VRAIL ||
           tid == RAILVPOWERH ||
           tid == VRAILROAD;
}

static inline bool railConnectsHorizontal(uint16_t raw) {
    uint16_t tid = raw & TILE_MASK;
    return (tid >= LHRAIL && tid <= LVRAIL10) ||
           tid == HRAIL ||
           tid == RAILHPOWERV ||
           tid == HRAILROAD;
}

bool MicropolisEngine::checkRoadConnection(int16_t x, int16_t y) const {
    // Check the 12 tiles bordering a 3x3 zone centered at (x, y)
    for (int d = -1; d <= 1; d++) {
        const int16_t coords[4][2] = {
            { (int16_t)(x + d), (int16_t)(y - 2) },
            { (int16_t)(x + d), (int16_t)(y + 2) },
            { (int16_t)(x - 2), (int16_t)(y + d) },
            { (int16_t)(x + 2), (int16_t)(y + d) }
        };
        for (int i = 0; i < 4; i++) {
            int nx = coords[i][0];
            int ny = coords[i][1];
            if (nx >= 0 && nx < WORLD_X && ny >= 0 && ny < WORLD_Y) {
                if (isRoad(map[ny][nx]) || isRail(map[ny][nx])) {
                    return true;
                }
            }
        }
    }

    // Also check immediate 4 neighbors for single-tile queries
    static const int8_t dxs[4] = { 0, 1, 0, -1 };
    static const int8_t dys[4] = { -1, 0, 1, 0 };
    for (int i = 0; i < 4; i++) {
        int nx = x + dxs[i];
        int ny = y + dys[i];
        if (nx >= 0 && nx < WORLD_X && ny >= 0 && ny < WORLD_Y) {
            if (isRoad(map[ny][nx]) || isRail(map[ny][nx])) {
                return true;
            }
        }
    }
    return false;
}

void MicropolisEngine::connectRoads(int16_t x, int16_t y) {
    if (x < 0 || x >= WORLD_X || y < 0 || y >= WORLD_Y) return;
    uint16_t raw = map[y][x];
    uint16_t tid = neutralizeRoad(raw & TILE_MASK);

    // Only auto-connect standard land road tiles (ROADS..INTERSECTION).
    // Preserve bridges (HBRIDGE/VBRIDGE) and crossings (HROADPOWER/VROADPOWER/HRAILROAD/VRAILROAD).
    if (tid < ROADS || tid > INTERSECTION) return;

    // 4-bit neighbor mask: North(1), East(2), South(4), West(8)
    uint8_t mask = 0;
    if (y > 0           && roadConnectsVertical(map[y - 1][x]))   mask |= 1;
    if (x < WORLD_X - 1 && roadConnectsHorizontal(map[y][x + 1])) mask |= 2;
    if (y < WORLD_Y - 1 && roadConnectsVertical(map[y + 1][x]))   mask |= 4;
    if (x > 0           && roadConnectsHorizontal(map[y][x - 1])) mask |= 8;

    map[y][x] = RoadTable[mask] | (raw & (uint16_t)(ALLBITS & ~ANIMBIT));
}

void MicropolisEngine::connectWires(int16_t x, int16_t y) {
    if (x < 0 || x >= WORLD_X || y < 0 || y >= WORLD_Y) return;
    uint16_t raw = map[y][x];
    uint16_t tid = raw & TILE_MASK;

    // Only auto-connect standard land wire tiles (LHPOWER..LVPOWER10).
    // Preserve water wires (HPOWER/VPOWER) and crossings.
    if (tid < LHPOWER || tid > LVPOWER10) return;

    // 4-bit neighbor mask: North(1), East(2), South(4), West(8)
    uint8_t mask = 0;
    if (y > 0           && wireConnectsVertical(map[y - 1][x]))   mask |= 1;
    if (x < WORLD_X - 1 && wireConnectsHorizontal(map[y][x + 1])) mask |= 2;
    if (y < WORLD_Y - 1 && wireConnectsVertical(map[y + 1][x]))   mask |= 4;
    if (x > 0           && wireConnectsHorizontal(map[y][x - 1])) mask |= 8;

    map[y][x] = WireTable[mask] | (raw & ALLBITS);
}

void MicropolisEngine::connectRails(int16_t x, int16_t y) {
    if (x < 0 || x >= WORLD_X || y < 0 || y >= WORLD_Y) return;
    uint16_t raw = map[y][x];
    uint16_t tid = raw & TILE_MASK;

    // Only auto-connect standard land rail tiles (LHRAIL..LVRAIL10).
    // Preserve rail bridges (HRAIL/VRAIL) and crossings.
    if (tid < LHRAIL || tid > LVRAIL10) return;

    // 4-bit neighbor mask: North(1), East(2), South(4), West(8)
    uint8_t mask = 0;
    if (y > 0           && railConnectsVertical(map[y - 1][x]))   mask |= 1;
    if (x < WORLD_X - 1 && railConnectsHorizontal(map[y][x + 1])) mask |= 2;
    if (y < WORLD_Y - 1 && railConnectsVertical(map[y + 1][x]))   mask |= 4;
    if (x > 0           && railConnectsHorizontal(map[y][x - 1])) mask |= 8;

    map[y][x] = RailTable[mask] | (raw & ALLBITS);
}

void MicropolisEngine::fixTileConnections(int16_t x, int16_t y) {
    connectRoads(x, y);
    connectWires(x, y);
    connectRails(x, y);
}

void MicropolisEngine::fixAdjacentConnections(int16_t x, int16_t y) {
    fixTileConnections(x, y);
    if (y > 0)           fixTileConnections(x, y - 1);
    if (x < WORLD_X - 1) fixTileConnections(x + 1, y);
    if (y < WORLD_Y - 1) fixTileConnections(x, y + 1);
    if (x > 0)           fixTileConnections(x - 1, y);
}

void MicropolisEngine::connectZonePerimeterWires(int16_t x, int16_t y, int16_t w, int16_t h) {
    int startX = -1;
    int endX = (w == 3) ? 1 : ((w == 4) ? 2 : 4);
    int startY = -1;
    int endY = (h == 3) ? 1 : ((h == 4) ? 2 : 4);

    for (int dx = startX; dx <= endX; dx++) {
        connectWires(x + dx, y + startY - 1);
        connectWires(x + dx, y + endY + 1);
    }
    for (int dy = startY; dy <= endY; dy++) {
        connectWires(x + startX - 1, y + dy);
        connectWires(x + endX + 1, y + dy);
    }
}

// -----------------------------------------------------------------------------
// Pollution Map Scanner (Canonical Micropolis scan.cpp / s_scan.c, 60 x 50)
// -----------------------------------------------------------------------------
int16_t MicropolisEngine::getPollutionValue(uint16_t tid) {
    if (tid < POWERBASE) {
        if (tid >= HTRFBASE) return 75;                   // Heavy traffic road (144..206)
        if (tid >= LTRFBASE) return 50;                   // Light traffic road (80..143)
        if (tid >= FIREBASE) return 90;                   // Active fire (56..63)
        if (tid >= RADTILE && tid <= RADTILE + 3) return 255; // Radioactive tile (52..55)
        return 0;
    }

    // Developed industrial zones (621..692) and industrial smokestack animations (852..915)
    if ((tid >= IZB - 4 && tid <= LASTIND) ||
        (tid >= SMOKEBASE && tid <= LASTSMOKE) ||
        (tid >= INDSMOKE_EXT && tid <= LASTINDSMOKE)) {
        return 50;
    }

    // Seaport (693..708), Airport (709..744), Coal Power Plant (745..760 & coal smoke 916..931)
    if ((tid >= PORTBASE && tid <= LASTPOWERPLANT) ||
        (tid >= COALSMOKE1 && tid <= LASTCOALSMOKE)) {
        return 50;
    }

    return 0; // Nuclear power, parks, residential, commercial, civic -> 0
}

void MicropolisEngine::doPollutionScan() {
    static uint8_t polTemp1[WORLD_Y_2][WORLD_X_2];
    static uint8_t polTemp2[WORLD_Y_2][WORLD_X_2];

    // Pass 1: Stateless per-tile pollution accumulation into 2x2 blocks (60 x 50)
    for (int py = 0; py < WORLD_Y_2; py++) {
        int wy0 = py * 2;
        for (int px = 0; px < WORLD_X_2; px++) {
            int wx0 = px * 2;
            int32_t p = 0;
            p += getPollutionValue(map[wy0][wx0] & TILE_MASK);
            p += getPollutionValue(map[wy0][wx0 + 1] & TILE_MASK);
            p += getPollutionValue(map[wy0 + 1][wx0] & TILE_MASK);
            p += getPollutionValue(map[wy0 + 1][wx0 + 1] & TILE_MASK);
            if (p > 255) p = 255;
            polTemp1[py][px] = (uint8_t)p;
        }
    }

    // Pass 2: First spatial diffusion pass (canonical s_scan.c doSmooth1: (edge + center) >> 2)
    for (int py = 0; py < WORLD_Y_2; py++) {
        for (int px = 0; px < WORLD_X_2; px++) {
            int32_t edge = (int32_t)polTemp1[py][px];
            if (px > 0)              edge += polTemp1[py][px - 1];
            if (px < WORLD_X_2 - 1)  edge += polTemp1[py][px + 1];
            if (py > 0)              edge += polTemp1[py - 1][px];
            if (py < WORLD_Y_2 - 1)  edge += polTemp1[py + 1][px];
            int32_t val = edge >> 2;
            if (val > 255) val = 255;
            polTemp2[py][px] = (uint8_t)val;
        }
    }

    // Pass 3: Second diffusion pass (canonical s_scan.c doSmooth2: (edge + center) >> 2)
    // Simultaneously compute pollutionAverage and hotspot (pollutionMaxX, pollutionMaxY)
    int32_t polSum = 0;
    int32_t polCnt = 0;
    int32_t polMax = 0;
    pollutionMaxX = -1;
    pollutionMaxY = -1;

    for (int py = 0; py < WORLD_Y_2; py++) {
        for (int px = 0; px < WORLD_X_2; px++) {
            int32_t edge = (int32_t)polTemp2[py][px];
            if (px > 0)              edge += polTemp2[py][px - 1];
            if (px < WORLD_X_2 - 1)  edge += polTemp2[py][px + 1];
            if (py > 0)              edge += polTemp2[py - 1][px];
            if (py < WORLD_Y_2 - 1)  edge += polTemp2[py + 1][px];
            int32_t val = edge >> 2;
            if (val > 255) val = 255;
            pollutionDensityMap[py][px] = (uint8_t)val;

            if (val > 0) {
                polSum += val;
                polCnt++;
                if (val > polMax || (val == polMax && simRandom(4) == 0)) {
                    polMax = val;
                    pollutionMaxX = (int16_t)(px * 2);
                    pollutionMaxY = (int16_t)(py * 2);
                }
            }
        }
    }

    pollutionAverage = (polCnt > 0) ? (int16_t)(polSum / polCnt) : 0;
}

// -----------------------------------------------------------------------------
// Crime & Police Coverage Scanner (Canonical Micropolis scan.cpp crimeScan)
// -----------------------------------------------------------------------------
void MicropolisEngine::doCrimeScan() {
    int16_t polA[SUB_Y + 1][SUB_X + 1];
    int16_t polB[SUB_Y + 1][SUB_X + 1];
    memset(polA, 0, sizeof(polA));
    memset(polB, 0, sizeof(polB));

    // 1. Seed police influence from active police stations scaled by policeEffect (0..1000)
    //    Canonical Micropolis zone.cpp: unpowered halves effect; no perimeter road halves again
    for (int y = 0; y < WORLD_Y; y++) {
        for (int x = 0; x < WORLD_X; x++) {
            uint16_t raw = map[y][x];
            if ((raw & ZONEBIT) == 0) continue;
            uint16_t tid = raw & TILE_MASK;
            if (tid == POLICESTATION || tid == POLICESTBASE) {
                bool powered = (raw & PWRBIT) != 0;
                int32_t strength = powered ? (int32_t)policeEffect : ((int32_t)policeEffect >> 1);
                int16_t rx = (int16_t)x;
                int16_t ry = (int16_t)y;
                if (!findPerimeterRoad(rx, ry)) {
                    strength >>= 1;
                }
                int32_t scaled = strength >> 1; // 0..500 pre-smooth -> ~250 core, ~125 adjacent 8x8
                int sx = x >> 3;
                int sy = y >> 3;
                int32_t cur = (int32_t)polA[sy][sx] + scaled;
                if (cur > 1000) cur = 1000;
                polA[sy][sx] = (int16_t)cur;
            }
        }
    }

    // 2. Two-pass spatial diffusion for police coverage radius (~16-24 tiles)
    for (int sy = 0; sy <= SUB_Y; sy++) {
        for (int sx = 0; sx <= SUB_X; sx++) {
            int32_t acc = (int32_t)polA[sy][sx] * 2;
            if (sx > 0)      acc += polA[sy][sx - 1];
            if (sx < SUB_X)  acc += polA[sy][sx + 1];
            if (sy > 0)      acc += polA[sy - 1][sx];
            if (sy < SUB_Y)  acc += polA[sy + 1][sx];
            polB[sy][sx] = (int16_t)(acc >> 2);
        }
    }
    for (int sy = 0; sy <= SUB_Y; sy++) {
        for (int sx = 0; sx <= SUB_X; sx++) {
            int32_t acc = (int32_t)polB[sy][sx] * 2;
            if (sx > 0)      acc += polB[sy][sx - 1];
            if (sx < SUB_X)  acc += polB[sy][sx + 1];
            if (sy > 0)      acc += polB[sy - 1][sx];
            if (sy < SUB_Y)  acc += polB[sy + 1][sx];
            int32_t v = acc >> 2;
            if (v > 255) v = 255;
            policeMap[sy][sx] = (uint8_t)v;
        }
    }

    // 3. Compute 60x50 (2x2-tile) crime rate map matching canonical Micropolis crimeScan():
    //    z = clamp(min(128 - landValue + popDensity, 300) - policeCoverage, 0, 250)
    //    Evaluated on all 2x2 cells with constructed tiles (tid >= ROADBASE);
    //    crimeAverage denominator includes policed cells reduced to 0.
    int32_t crSum = 0;
    int32_t crCnt = 0;
    int32_t crMax = 0;
    crimeMaxX = -1;
    crimeMaxY = -1;

    for (int py = 0; py < WORLD_Y_2; py++) {
        int wy0 = py << 1;
        int sy  = py >> 2;
        for (int px = 0; px < WORLD_X_2; px++) {
            int wx0 = px << 1;
            bool hasConstructed = false;
            for (int dy = 0; dy < 2 && !hasConstructed; dy++) {
                for (int dx = 0; dx < 2; dx++) {
                    uint16_t tid = map[wy0 + dy][wx0 + dx] & TILE_MASK;
                    if (tid >= ROADBASE) {
                        hasConstructed = true;
                        break;
                    }
                }
            }

            if (!hasConstructed) {
                crimeRateMap[py][px] = 0;
                continue;
            }

            int sx = px >> 2;
            int32_t lv = (int32_t)landValueMem[sy][sx];
            if (lv <= 0) {
                crimeRateMap[py][px] = 0;
                continue;
            }

            crCnt++;
            int32_t z = (128 - lv) + (int32_t)popDensityMem[sy][sx];
            if (z > 300) z = 300;
            z -= (int32_t)policeMap[sy][sx];
            if (z < 0) z = 0;
            if (z > 250) z = 250;
            crimeRateMap[py][px] = (uint8_t)z;
            crSum += z;

            if (z > 0 && (z > crMax || (z == crMax && simRandom(4) == 0))) {
                crMax = z;
                crimeMaxX = (int16_t)wx0;
                crimeMaxY = (int16_t)wy0;
            }
        }
    }

    crimeAverage = (crCnt > 0) ? (int16_t)(crSum / crCnt) : 0;
}

// -----------------------------------------------------------------------------
// Fire Station Coverage Scanner (Canonical Micropolis scan.cpp fireAnalysis)
// -----------------------------------------------------------------------------
void MicropolisEngine::doFireScan() {
    int16_t firA[SUB_Y + 1][SUB_X + 1];
    int16_t firB[SUB_Y + 1][SUB_X + 1];
    memset(firA, 0, sizeof(firA));
    memset(firB, 0, sizeof(firB));

    // 1. Seed fire station influence scaled by fireEffect (0..1000)
    //    Canonical Micropolis zone.cpp: unpowered halves effect; no perimeter road halves again
    for (int y = 0; y < WORLD_Y; y++) {
        for (int x = 0; x < WORLD_X; x++) {
            uint16_t raw = map[y][x];
            if ((raw & ZONEBIT) == 0) continue;
            uint16_t tid = raw & TILE_MASK;
            if (tid == FIRESTATION || tid == FIRESTBASE) {
                bool powered = (raw & PWRBIT) != 0;
                int32_t strength = powered ? (int32_t)fireEffect : ((int32_t)fireEffect >> 1);
                int16_t rx = (int16_t)x;
                int16_t ry = (int16_t)y;
                if (!findPerimeterRoad(rx, ry)) {
                    strength >>= 1;
                }
                int32_t scaled = strength >> 1; // 0..500 pre-smooth -> ~250 core, ~125 adjacent 8x8
                int sx = x >> 3;
                int sy = y >> 3;
                int32_t cur = (int32_t)firA[sy][sx] + scaled;
                if (cur > 1000) cur = 1000;
                firA[sy][sx] = (int16_t)cur;
            }
        }
    }

    // 2. Two-pass spatial diffusion for fire station coverage radius (~16-24 tiles)
    for (int sy = 0; sy <= SUB_Y; sy++) {
        for (int sx = 0; sx <= SUB_X; sx++) {
            int32_t acc = (int32_t)firA[sy][sx] * 2;
            if (sx > 0)      acc += firA[sy][sx - 1];
            if (sx < SUB_X)  acc += firA[sy][sx + 1];
            if (sy > 0)      acc += firA[sy - 1][sx];
            if (sy < SUB_Y)  acc += firA[sy + 1][sx];
            firB[sy][sx] = (int16_t)(acc >> 2);
        }
    }
    for (int sy = 0; sy <= SUB_Y; sy++) {
        for (int sx = 0; sx <= SUB_X; sx++) {
            int32_t acc = (int32_t)firB[sy][sx] * 2;
            if (sx > 0)      acc += firB[sy][sx - 1];
            if (sx < SUB_X)  acc += firB[sy][sx + 1];
            if (sy > 0)      acc += firB[sy - 1][sx];
            if (sy < SUB_Y)  acc += firB[sy + 1][sx];
            int32_t v = acc >> 2;
            if (v > 255) v = 255;
            fireStMap[sy][sx] = (uint8_t)v;
        }
    }
}

// -----------------------------------------------------------------------------
// Active Fire Spread & Suppression (Canonical Micropolis s_sim.c DoFire / FireZone)
// -----------------------------------------------------------------------------
void MicropolisEngine::fireZone(int16_t x, int16_t y, uint16_t tile) {
    incRateOfGrowth(x, y, -20);

    uint16_t tid = tile & TILE_MASK;
    int endD = 1;
    if (tid == AIRPORT || tid == AIRPORTBASE) {
        endD = 4;
    } else if (tid == POWERPLANT || tid == COALBASE ||
               tid == NUCLEAR || tid == NUCLEARBASE ||
               tid == STADIUM || tid == FULLSTADIUM || tid == STADIUMBASE ||
               tid == PORT || tid == PORTBASE) {
        endD = 2;
    }

    for (int dy = -1; dy <= endD; dy++) {
        for (int dx = -1; dx <= endD; dx++) {
            int16_t nx = x + dx;
            int16_t ny = y + dy;
            if (nx >= 0 && nx < WORLD_X && ny >= 0 && ny < WORLD_Y) {
                uint16_t cur = map[ny][nx];
                if ((cur & TILE_MASK) >= ROADBASE) {
                    map[ny][nx] = (cur | BULLBIT) & (uint16_t)(~(PWRBIT | CONDBIT | ZONEBIT));
                }
            }
        }
    }
}

void MicropolisEngine::doFire(int16_t x, int16_t y) {
    static const int8_t DX[4] = { -1, 0, 1, 0 };
    static const int8_t DY[4] = {  0, -1, 0, 1 };

    // 1. Spread to adjacent burnable tiles (1/8 chance per cardinal neighbor)
    for (int z = 0; z < 4; z++) {
        if (simRandom(8) == 0) {
            int16_t nx = x + DX[z];
            int16_t ny = y + DY[z];
            if (nx >= 0 && nx < WORLD_X && ny >= 0 && ny < WORLD_Y) {
                uint16_t c = map[ny][nx];
                if (c & BURNBIT) {
                    if (c & ZONEBIT) {
                        fireZone(nx, ny, c);
                        if ((c & TILE_MASK) > IZB) {
                            makeExplosionAt((int16_t)(nx * 16 + 8), (int16_t)(ny * 16 + 8));
                        }
                    }
                    map[ny][nx] = (uint16_t)(FIRE + simRandom(4)) | ANIMBIT | BULLBIT;
                }
            }
        }
    }

    // 2. Burnout / suppression probability governed by local fire station coverage (fireStMap)
    uint8_t cov = fireStMap[y >> 3][x >> 3];
    uint32_t rate = 10;
    if (cov > 0) {
        rate = 3;
        if (cov > 20)  rate = 2;
        if (cov > 100) rate = 1;
    }
    if (simRandom(rate) == 0) {
        map[y][x] = (uint16_t)(RUBBLE + simRandom(4)) | BULLBIT;
    }
}

// -----------------------------------------------------------------------------
// Zone Scanning & Growth Simulation (Canonical Micropolis zone.cpp R/C/I)
// -----------------------------------------------------------------------------
void MicropolisEngine::updatePopDensity() {
    uint8_t rawDen[SUB_Y + 1][SUB_X + 1];
    memset(rawDen, 0, sizeof(rawDen));

    for (int sy = 0; sy <= SUB_Y; sy++) {
        int yEnd = ((sy + 1) * 8 < WORLD_Y) ? (sy + 1) * 8 : WORLD_Y;
        for (int sx = 0; sx <= SUB_X; sx++) {
            int xEnd = ((sx + 1) * 8 < WORLD_X) ? (sx + 1) * 8 : WORLD_X;
            int32_t blockPop = 0;
            for (int y = sy * 8; y < yEnd; y++) {
                for (int x = sx * 8; x < xEnd; x++) {
                    uint16_t raw = map[y][x];
                    if ((raw & ZONEBIT) == 0) continue;
                    uint16_t tid = raw & TILE_MASK;
                    if (isResidential(raw)) {
                        if (tid == FREEZ) {
                            blockPop += doFreePop(x, y);
                        } else if (tid >= RZB && tid < HOSPITALBASE) {
                            blockPop += getResZonePop(tid);
                        }
                    } else if (isCommercial(raw)) {
                        if (tid >= CZB && tid <= LASTCOM) {
                            blockPop += getComZonePop(tid) * 8;
                        }
                    } else if (isIndustrial(raw)) {
                        if (tid >= IZB && tid <= LASTIND) {
                            blockPop += getIndZonePop(tid) * 8;
                        }
                    }
                }
            }
            int32_t scaled = blockPop * 10;
            if (scaled > 254) scaled = 254;
            rawDen[sy][sx] = (uint8_t)scaled;
        }
    }

    // Gentle spatial smoothing so isolated 8-house lots stay single-family (<64)
    // while clustered residential / mixed-use neighborhoods densify (>64).
    for (int sy = 0; sy <= SUB_Y; sy++) {
        for (int sx = 0; sx <= SUB_X; sx++) {
            int32_t acc = (int32_t)rawDen[sy][sx] * 4;
            if (sy > 0)      acc += rawDen[sy - 1][sx];
            if (sy < SUB_Y)  acc += rawDen[sy + 1][sx];
            if (sx > 0)      acc += rawDen[sy][sx - 1];
            if (sx < SUB_X)  acc += rawDen[sy][sx + 1];
            int32_t val = acc >> 3;
            if (val > 254) val = 254;
            popDensityMem[sy][sx] = (uint8_t)val;
        }
    }
}

int16_t MicropolisEngine::doFreePop(int16_t x, int16_t y) const {
    int16_t count = 0;
    for (int dy = -1; dy <= 1; dy++) {
        for (int dx = -1; dx <= 1; dx++) {
            int nx = x + dx;
            int ny = y + dy;
            if (nx >= 0 && nx < WORLD_X && ny >= 0 && ny < WORLD_Y) {
                uint16_t tid = map[ny][nx] & TILE_MASK;
                if (tid >= LHTHR && tid <= HHTHR) {
                    count++;
                }
            }
        }
    }
    return count;
}

int16_t MicropolisEngine::getResZonePop(uint16_t tid) {
    if (tid < RZB || tid >= HOSPITALBASE) return 0;
    int16_t czDen = (int16_t)(((tid - RZB) / 9) % 4);
    return (int16_t)(czDen * 8 + 16); // 16, 24, 32, 40
}

int16_t MicropolisEngine::evalRes(int16_t x, int16_t y, int traf) const {
    if (traf < 0) return -3000;
    int sx = x >> 3;
    int sy = y >> 3;
    if (sx < 0 || sx > SUB_X || sy < 0 || sy > SUB_Y) return 0;

    int32_t value = (int32_t)landValueMem[sy][sx] - (int32_t)getPollutionDensity(x, y);
    if (value < 0) {
        value = 0;
    } else {
        value *= 32;
    }
    if (value > 6000) {
        value = 6000;
    }
    return (int16_t)(value - 3000);
}

int16_t MicropolisEngine::evalLot(int16_t x, int16_t y) const {
    if (x < 0 || x >= WORLD_X || y < 0 || y >= WORLD_Y) return -1;
    uint16_t tid = map[y][x] & TILE_MASK;
    if (tid == FREEZ) return -1;
    if (tid != DIRT && (tid < RESBASE || tid > RESBASE + 8)) {
        return -1;
    }

    int16_t score = 1;
    static const int8_t dx[4] = { 0, 1, 0, -1 };
    static const int8_t dy[4] = { -1, 0, 1, 0 };
    for (int i = 0; i < 4; i++) {
        int nx = x + dx[i];
        int ny = y + dy[i];
        if (nx >= 0 && nx < WORLD_X && ny >= 0 && ny < WORLD_Y) {
            uint16_t nRaw = map[ny][nx];
            if (isRoad(nRaw) || isRail(nRaw)) {
                score++;
            }
        }
    }
    return score;
}

void MicropolisEngine::buildHouse(int16_t x, int16_t y, int16_t value, bool zonePower) {
    static const int8_t ZeX[9] = { 0, -1,  0,  1, -1, 1, -1, 0, 1 };
    static const int8_t ZeY[9] = { 0, -1, -1, -1,  0, 0,  1, 1, 1 };

    int16_t hscore = 0;
    int bestLot = 0;

    for (int z = 1; z <= 8; z++) {
        int16_t xx = x + ZeX[z];
        int16_t yy = y + ZeY[z];
        if (xx >= 0 && xx < WORLD_X && yy >= 0 && yy < WORLD_Y) {
            int16_t score = evalLot(xx, yy);
            if (score != -1) {
                if (score > hscore) {
                    hscore = score;
                    bestLot = z;
                } else if (score == hscore && simRandom(8) == 0) {
                    bestLot = z;
                }
            }
        }
    }

    if (bestLot > 0) {
        int16_t xx = x + ZeX[bestLot];
        int16_t yy = y + ZeY[bestLot];
        uint16_t houseTile = (uint16_t)(HOUSE + value * 3 + simRandom(3));
        uint16_t flags = BULLBIT | BURNBIT | CONDBIT | (zonePower ? PWRBIT : 0);
        map[yy][xx] = houseTile | flags;
    }
}

void MicropolisEngine::resPlop(int16_t x, int16_t y, int16_t den, int16_t value, bool zonePower) {
    uint16_t base = (uint16_t)(((value * 4) + den) * 9 + RZB);
    placeZone(x, y, 3, 3, base);
    if (zonePower) {
        for (int dy = -1; dy <= 1; dy++) {
            for (int dx = -1; dx <= 1; dx++) {
                int nx = x + dx;
                int ny = y + dy;
                if (nx >= 0 && nx < WORLD_X && ny >= 0 && ny < WORLD_Y) {
                    map[ny][nx] |= PWRBIT;
                }
            }
        }
    }
}

void MicropolisEngine::doResIn(int16_t x, int16_t y, int16_t pop, int16_t value, bool zonePower) {
    int sx = x >> 3;
    int sy = y >> 3;
    if (getPollutionDensity(x, y) > 128) return;

    uint16_t tid = map[y][x] & TILE_MASK;
    if (tid == FREEZ) {
        if (pop < 8) {
            buildHouse(x, y, value, zonePower);
            incRateOfGrowth(x, y, 1);
            return;
        }
        if (sx >= 0 && sx <= SUB_X && sy >= 0 && sy <= SUB_Y && popDensityMem[sy][sx] > 64) {
            resPlop(x, y, 0, value, zonePower);
            incRateOfGrowth(x, y, 8);
            return;
        }
        return;
    }

    if (pop < 40) {
        resPlop(x, y, (int16_t)((pop / 8) - 1), value, zonePower);
        incRateOfGrowth(x, y, 8);
    }
}

void MicropolisEngine::doResOut(int16_t x, int16_t y, int16_t pop, int16_t value, bool zonePower) {
    if (pop == 0) return;

    if (pop > 16) {
        resPlop(x, y, (int16_t)((pop - 24) / 8), value, zonePower);
        incRateOfGrowth(x, y, -8);
        return;
    }

    uint16_t pwrFlag = zonePower ? PWRBIT : 0;

    if (pop == 16) {
        incRateOfGrowth(x, y, -8);
        map[y][x] = FREEZ | BULLBIT | BURNBIT | CONDBIT | ZONEBIT | pwrFlag;
        for (int dy = -1; dy <= 1; dy++) {
            for (int dx = -1; dx <= 1; dx++) {
                if (dx == 0 && dy == 0) continue;
                int nx = x + dx;
                int ny = y + dy;
                if (nx >= 0 && nx < WORLD_X && ny >= 0 && ny < WORLD_Y) {
                    uint16_t houseTile = (uint16_t)(LHTHR + value * 3 + simRandom(3));
                    map[ny][nx] = houseTile | BULLBIT | BURNBIT | CONDBIT | pwrFlag;
                }
            }
        }
        return;
    }

    // pop < 16 (single-family houses around FREEZ): remove one house back to vacant plot slot
    incRateOfGrowth(x, y, -1);
    for (int dy = -1; dy <= 1; dy++) {
        for (int dx = -1; dx <= 1; dx++) {
            if (dx == 0 && dy == 0) continue;
            int nx = x + dx;
            int ny = y + dy;
            if (nx >= 0 && nx < WORLD_X && ny >= 0 && ny < WORLD_Y) {
                uint16_t tid = map[ny][nx] & TILE_MASK;
                if (tid >= LHTHR && tid <= HHTHR) {
                    uint16_t vacantTile = (uint16_t)(RESBASE + (dy + 1) * 3 + (dx + 1));
                    map[ny][nx] = vacantTile | BULLBIT | BURNBIT | CONDBIT | pwrFlag;
                    return;
                }
            }
        }
    }
}

void MicropolisEngine::makeHospital(int16_t x, int16_t y, bool zonePower) {
    uint16_t targetCenter = 0;
    if (needHospital > 0) {
        targetCenter = HOSPITAL;
        needHospital = 0;
    } else if (needChurch > 0) {
        targetCenter = CHURCH;
        needChurch = 0;
    } else {
        return;
    }

    placeZone(x, y, 3, 3, targetCenter);
    if (zonePower) {
        for (int dy = -1; dy <= 1; dy++) {
            for (int dx = -1; dx <= 1; dx++) {
                int nx = x + dx;
                int ny = y + dy;
                if (nx >= 0 && nx < WORLD_X && ny >= 0 && ny < WORLD_Y) {
                    map[ny][nx] |= PWRBIT;
                }
            }
        }
    }
}

void MicropolisEngine::doHospChur(int16_t x, int16_t y, bool zonePower) {
    uint16_t tid = map[y][x] & TILE_MASK;
    bool revert = false;

    if (tid == HOSPITAL || (tid >= HOSPITALBASE && tid < CHURCHBASE)) {
        scanHospitalPop++;
        if (needHospital == -1 && simRandom(20) == 0) {
            revert = true;
        }
    } else if (tid == CHURCH || (tid >= CHURCHBASE && tid <= LASTRES)) {
        scanChurchPop++;
        if (needChurch == -1 && simRandom(20) == 0) {
            revert = true;
        }
    }

    if (revert) {
        placeZone(x, y, 3, 3, FREEZ);
        if (zonePower) {
            for (int dy = -1; dy <= 1; dy++) {
                for (int dx = -1; dx <= 1; dx++) {
                    int nx = x + dx;
                    int ny = y + dy;
                    if (nx >= 0 && nx < WORLD_X && ny >= 0 && ny < WORLD_Y) {
                        map[ny][nx] |= PWRBIT;
                    }
                }
            }
        }
    }
}

void MicropolisEngine::doResidential(int16_t x, int16_t y, bool zonePower) {
    uint16_t tid = map[y][x] & TILE_MASK;

    // Hospitals (405..413) and Churches (414..422) have dedicated lifecycle logic
    if (tid >= HOSPITALBASE && tid <= LASTRES) {
        doHospChur(x, y, zonePower);
        return;
    }

    scanResZonePop++;
    int16_t tpop = (tid == FREEZ) ? doFreePop(x, y) : getResZonePop(tid);
    scanResPop += tpop;

    int trfGood = 1;
    if (tpop > (int16_t)simRandom(35)) {
        trfGood = makeTraffic(x, y, ZT_RESIDENTIAL);
    }

    if (trfGood == -1) {
        int16_t value = getLandPollutionValue(x, y);
        doResOut(x, y, tpop, value, zonePower);
        return;
    }

    if (tid == FREEZ || simRandom(8) == 0) {
        int32_t locValve = evalRes(x, y, trfGood);
        int32_t zscore = (int32_t)stats.resValve + locValve;
        if (!zonePower) {
            zscore = -500;
        }

        if (zscore > -350 && ((zscore - 26380) > (int32_t)simRandom16Signed())) {
            if (tpop == 0 && simRandom(8) == 0) {
                makeHospital(x, y, zonePower);
                return;
            }
            int16_t value = getLandPollutionValue(x, y);
            doResIn(x, y, tpop, value, zonePower);
            return;
        }

        if (zscore < 350 && ((zscore + 26380) < (int32_t)simRandom16Signed())) {
            int16_t value = getLandPollutionValue(x, y);
            doResOut(x, y, tpop, value, zonePower);
        }
    }
}

void MicropolisEngine::updateLandValueAndComRate() {
    // 1. Compute population-weighted city center of mass (canonical Micropolis popDenScan)
    int64_t popSumX = 0, popSumY = 0, popWeight = 0;
    int32_t zoneSumX = 0, zoneSumY = 0, zoneCnt = 0;
    for (int y = 0; y < WORLD_Y; y++) {
        for (int x = 0; x < WORLD_X; x++) {
            uint16_t raw = map[y][x];
            if ((raw & ZONEBIT) == 0) continue;
            zoneSumX += x;
            zoneSumY += y;
            zoneCnt++;

            uint16_t tid = raw & TILE_MASK;
            int32_t w = 0;
            if (isResidential(raw)) {
                if (tid == FREEZ) w = doFreePop(x, y);
                else if (tid >= RZB && tid < HOSPITALBASE) w = getResZonePop(tid);
                else w = 8; // Hospital / Church
            } else if (isCommercial(raw)) {
                if (tid >= CZB && tid <= LASTCOM) w = getComZonePop(tid) * 8;
            } else if (isIndustrial(raw)) {
                if (tid >= IZB && tid <= LASTIND) w = getIndZonePop(tid) * 8;
            } else {
                w = 4; // Civic / special infrastructure
            }
            if (w > 0) {
                popSumX += (int64_t)x * w;
                popSumY += (int64_t)y * w;
                popWeight += w;
            }
        }
    }
    if (popWeight > 0) {
        cityCenterX = (int16_t)(popSumX / popWeight);
        cityCenterY = (int16_t)(popSumY / popWeight);
    } else if (zoneCnt > 0) {
        cityCenterX = (int16_t)(zoneSumX / zoneCnt);
        cityCenterY = (int16_t)(zoneSumY / zoneCnt);
    } else {
        cityCenterX = WORLD_X / 2;
        cityCenterY = WORLD_Y / 2;
    }

    // 2. Update comRateMap (city-center distance rating) and landValueMem
    int32_t lvSum = 0;
    int32_t lvCount = 0;
    for (int sy = 0; sy <= SUB_Y; sy++) {
        for (int sx = 0; sx <= SUB_X; sx++) {
            int bx = sx * 8 + 4;
            int by = sy * 8 + 4;
            int dist = abs(bx - cityCenterX) + abs(by - cityCenterY);

            // Commercial distance score: +64 at city center, -64 in far suburbs
            int32_t cRate = 64 - (dist * 2);
            if (cRate > 64) cRate = 64;
            if (cRate < -64) cRate = -64;
            comRateMap[sy][sx] = (int16_t)cRate;

            // Terrain amenities & constructed-tile check in this 8x8 block
            int32_t terrainBonus = 0;
            bool hasDeveloped = false;
            int yEnd = ((sy + 1) * 8 < WORLD_Y) ? (sy + 1) * 8 : WORLD_Y;
            int xEnd = ((sx + 1) * 8 < WORLD_X) ? (sx + 1) * 8 : WORLD_X;
            for (int y = sy * 8; y < yEnd; y++) {
                for (int x = sx * 8; x < xEnd; x++) {
                    uint16_t raw = map[y][x];
                    if ((raw & TILE_MASK) >= ROADBASE) hasDeveloped = true;
                    if (isPark(raw))       terrainBonus += 12;
                    else if (isWater(raw)) terrainBonus += 4;
                    else if (isTree(raw))  terrainBonus += 2;
                }
            }
            if (terrainBonus > 96) terrainBonus = 96;

            // Canonical Micropolis distance penalty: (34 - min(dist / 2, 34)) * 4 (68-tile radius)
            int distPenalty = dist >> 1;
            if (distPenalty > 34) distPenalty = 34;

            // Average the 4x4 pollutionDensityMap cells covering this 8x8 macro block
            int32_t blockPolSum = 0;
            int32_t blockPolCnt = 0;
            int pyEnd = ((sy + 1) * 4 < WORLD_Y_2) ? (sy + 1) * 4 : WORLD_Y_2;
            int pxEnd = ((sx + 1) * 4 < WORLD_X_2) ? (sx + 1) * 4 : WORLD_X_2;
            for (int py = sy * 4; py < pyEnd; py++) {
                for (int px = sx * 4; px < pxEnd; px++) {
                    blockPolSum += pollutionDensityMap[py][px];
                    blockPolCnt++;
                }
            }
            int32_t blockPol = (blockPolCnt > 0) ? (blockPolSum / blockPolCnt) : 0;

            int32_t lv = (34 - distPenalty) * 4 + terrainBonus - blockPol;
            if (lv < 1) lv = 1;
            if (lv > 250) lv = 250;
            landValueMem[sy][sx] = (uint8_t)lv;

            // Canonical Micropolis PTLScan: average land value over developed blocks only
            if (hasDeveloped) {
                lvSum += lv;
                lvCount++;
            }
        }
    }
    landValueAverage = (lvCount > 0) ? (int16_t)(lvSum / lvCount) : 128;
}

int16_t MicropolisEngine::getLandPollutionValue(int16_t x, int16_t y) const {
    int sx = x >> 3;
    int sy = y >> 3;
    if (sx < 0 || sx > SUB_X || sy < 0 || sy > SUB_Y) return 0;
    int16_t landVal = (int16_t)landValueMem[sy][sx] - (int16_t)getPollutionDensity(x, y);
    if (landVal < 30)  return 0;
    if (landVal < 80)  return 1;
    if (landVal < 150) return 2;
    return 3;
}

int16_t MicropolisEngine::getComZonePop(uint16_t tid) {
    if (tid < CZB || tid > LASTCOM) return 0;
    int16_t czDen = (int16_t)(((tid - CZB) / 9) % 5);
    return (int16_t)(czDen + 1); // 1..5
}

int16_t MicropolisEngine::evalCom(int16_t x, int16_t y, int traf) const {
    if (traf < 0) return -3000;
    int sx = x >> 3;
    int sy = y >> 3;
    if (sx < 0 || sx > SUB_X || sy < 0 || sy > SUB_Y) return 0;
    return comRateMap[sy][sx];
}

void MicropolisEngine::comPlop(int16_t x, int16_t y, int16_t den, int16_t value, bool zonePower) {
    uint16_t base = (uint16_t)(((value * 5) + den) * 9 + CZB);
    placeZone(x, y, 3, 3, base);
    if (zonePower) {
        for (int dy = -1; dy <= 1; dy++) {
            for (int dx = -1; dx <= 1; dx++) {
                int nx = x + dx;
                int ny = y + dy;
                if (nx >= 0 && nx < WORLD_X && ny >= 0 && ny < WORLD_Y) {
                    map[ny][nx] |= PWRBIT;
                }
            }
        }
    }
}

void MicropolisEngine::doComIn(int16_t x, int16_t y, int16_t pop, int16_t value, bool zonePower) {
    // Land value caps maximum commercial density (canonical Micropolis zone.cpp)
    int16_t z = (int16_t)(landValueMem[y >> 3][x >> 3] >> 5); // 0..7
    if (pop > z) return;

    if (pop < 5) {
        comPlop(x, y, pop, value, zonePower);
        incRateOfGrowth(x, y, 8);
    }
}

void MicropolisEngine::doComOut(int16_t x, int16_t y, int16_t pop, int16_t value, bool zonePower) {
    if (pop > 1) {
        comPlop(x, y, (int16_t)(pop - 2), value, zonePower);
        incRateOfGrowth(x, y, -8);
        return;
    }
    if (pop == 1) {
        placeZone(x, y, 3, 3, COMCLR);
        if (zonePower) {
            for (int dy = -1; dy <= 1; dy++) {
                for (int dx = -1; dx <= 1; dx++) {
                    int nx = x + dx;
                    int ny = y + dy;
                    if (nx >= 0 && nx < WORLD_X && ny >= 0 && ny < WORLD_Y) {
                        map[ny][nx] |= PWRBIT;
                    }
                }
            }
        }
        incRateOfGrowth(x, y, -8);
    }
}

void MicropolisEngine::doCommercial(int16_t x, int16_t y, bool zonePower) {
    scanComZonePop++;

    uint16_t tid = map[y][x] & TILE_MASK;
    int16_t tpop = (tid == COMCLR) ? 0 : getComZonePop(tid);
    scanComPop += tpop;

    int trfGood = 1;
    if (tpop > (int16_t)simRandom(6)) {
        trfGood = makeTraffic(x, y, ZT_COMMERCIAL);
    }

    if (trfGood == -1) {
        // No perimeter road/rail -> immediate decay
        int16_t value = getLandPollutionValue(x, y);
        doComOut(x, y, tpop, value, zonePower);
        return;
    }

    if (simRandom(8) == 0) {
        int32_t locValve = evalCom(x, y, trfGood);
        int32_t zscore = (int32_t)stats.comValve + locValve;
        if (!zonePower) {
            zscore = -500;
        }

        if (trfGood != 0 && zscore > -350 && ((zscore - 26380) > (int32_t)simRandom16Signed())) {
            int16_t value = getLandPollutionValue(x, y);
            doComIn(x, y, tpop, value, zonePower);
            return;
        }

        if (zscore < 350 && ((zscore + 26380) < (int32_t)simRandom16Signed())) {
            int16_t value = getLandPollutionValue(x, y);
            doComOut(x, y, tpop, value, zonePower);
        }
    }
}

void MicropolisEngine::incRateOfGrowth(int16_t x, int16_t y, int16_t amount) {
    int sx = x >> 3;
    int sy = y >> 3;
    if (sx < 0 || sx > SUB_X || sy < 0 || sy > SUB_Y) return;
    int32_t v = (int32_t)rateOGMem[sy][sx] + amount;
    if (v > 200) v = 200;
    if (v < -200) v = -200;
    rateOGMem[sy][sx] = (int16_t)v;
}

int16_t MicropolisEngine::getIndZonePop(uint16_t tid) {
    if (tid < IZB || tid > LASTIND) return 0;
    int16_t czDen = (int16_t)(((tid - IZB) / 9) % 4);
    return (int16_t)(czDen + 1); // 1..4
}

int16_t MicropolisEngine::evalInd(int traf) {
    if (traf < 0) return -1000;
    return 0;
}

void MicropolisEngine::setSmoke(int16_t x, int16_t y, bool zonePower) {
    static const bool aniThis[8]       = { true, false, true, true, false, false, true, true };
    static const int8_t dx1[8]         = { -1, 0,  1,  0, 0, 0,  0,  1 };
    static const int8_t dy1[8]         = { -1, 0, -1, -1, 0, 0, -1, -1 };
    static const uint16_t animTile[8]  = {
        SMOKEBASE + 0,  0, SMOKEBASE + 36, SMOKEBASE + 44,
        0,              0, SMOKEBASE + 52, SMOKEBASE + 60
    };
    static const uint16_t staticTile[8] = {
        IND_SMOKE_ST0, 0, IND_SMOKE_ST2, IND_SMOKE_ST3,
        0,             0, IND_SMOKE_ST6, IND_SMOKE_ST7
    };

    uint16_t tid = map[y][x] & TILE_MASK;
    if (tid < IZB || tid > LASTIND) return;

    int z = ((int)(tid - IZB) / 9) & 7;
    if (!aniThis[z]) return;

    int nx = x + dx1[z];
    int ny = y + dy1[z];
    if (nx < 0 || nx >= WORLD_X || ny < 0 || ny >= WORLD_Y) return;

    uint16_t cur = map[ny][nx];
    uint16_t curTid = cur & TILE_MASK;
    if (zonePower) {
        if ((cur & ANIMBIT) == 0 || curTid < animTile[z] || curTid >= animTile[z] + 4) {
            map[ny][nx] = animTile[z] | ANIMBIT | CONDBIT | PWRBIT | BULLBIT | BURNBIT;
        }
    } else {
        if ((cur & ANIMBIT) != 0 || curTid != staticTile[z]) {
            map[ny][nx] = staticTile[z] | CONDBIT | BULLBIT | BURNBIT;
        }
    }
}

void MicropolisEngine::indPlop(int16_t x, int16_t y, int16_t den, int16_t value, bool zonePower) {
    uint16_t base = (uint16_t)(((value * 4) + den) * 9 + IZB);
    placeZone(x, y, 3, 3, base);
    if (zonePower) {
        for (int dy = -1; dy <= 1; dy++) {
            for (int dx = -1; dx <= 1; dx++) {
                int nx = x + dx;
                int ny = y + dy;
                if (nx >= 0 && nx < WORLD_X && ny >= 0 && ny < WORLD_Y) {
                    map[ny][nx] |= PWRBIT;
                }
            }
        }
    }
    setSmoke(x, y, zonePower);
}

void MicropolisEngine::doIndIn(int16_t x, int16_t y, int16_t pop, int16_t value, bool zonePower) {
    if (pop < 4) {
        indPlop(x, y, pop, value, zonePower);
        incRateOfGrowth(x, y, 8);
    }
}

void MicropolisEngine::doIndOut(int16_t x, int16_t y, int16_t pop, int16_t value, bool zonePower) {
    if (pop > 1) {
        indPlop(x, y, (int16_t)(pop - 2), value, zonePower);
        incRateOfGrowth(x, y, -8);
        return;
    }
    if (pop == 1) {
        placeZone(x, y, 3, 3, INDCLR);
        if (zonePower) {
            for (int dy = -1; dy <= 1; dy++) {
                for (int dx = -1; dx <= 1; dx++) {
                    int nx = x + dx;
                    int ny = y + dy;
                    if (nx >= 0 && nx < WORLD_X && ny >= 0 && ny < WORLD_Y) {
                        map[ny][nx] |= PWRBIT;
                    }
                }
            }
        }
        incRateOfGrowth(x, y, -8);
    }
}

void MicropolisEngine::doIndustrial(int16_t x, int16_t y, bool zonePower) {
    scanIndZonePop++;
    setSmoke(x, y, zonePower);

    uint16_t tid = map[y][x] & TILE_MASK;
    int16_t tpop = (tid == INDCLR) ? 0 : getIndZonePop(tid);
    scanIndPop += tpop;

    int trfGood = 1;
    if (tpop > (int16_t)simRandom(6)) {
        trfGood = makeTraffic(x, y, ZT_INDUSTRIAL);
    }

    if (trfGood == -1) {
        // No perimeter road/rail -> immediate decay
        doIndOut(x, y, tpop, (int16_t)simRandom(2), zonePower);
        return;
    }

    if (simRandom(8) == 0) {
        int32_t zscore = (int32_t)stats.indValve + (int32_t)evalInd(trfGood);
        if (!zonePower) {
            zscore = -500;
        }

        if (zscore > -350 && ((zscore - 26380) > (int32_t)simRandom16Signed())) {
            doIndIn(x, y, tpop, (int16_t)simRandom(2), zonePower);
            return;
        }

        if (zscore < 350 && ((zscore + 26380) < (int32_t)simRandom16Signed())) {
            doIndOut(x, y, tpop, (int16_t)simRandom(2), zonePower);
        }
    }
}

void MicropolisEngine::setCoalSmoke(int16_t x, int16_t y) {
    static const uint16_t SmTb[4] = { COALSMOKE1, COALSMOKE2, COALSMOKE3, COALSMOKE4 };
    static const int8_t dx[4] = { 1, 2, 1, 2 };
    static const int8_t dy[4] = { -1, -1, 0, 0 };

    for (int i = 0; i < 4; i++) {
        int nx = x + dx[i];
        int ny = y + dy[i];
        if (nx >= 0 && nx < WORLD_X && ny >= 0 && ny < WORLD_Y) {
            uint16_t cur = map[ny][nx];
            uint16_t curTid = cur & TILE_MASK;
            if ((cur & ANIMBIT) == 0 || curTid < SmTb[i] || curTid >= SmTb[i] + 4) {
                map[ny][nx] = SmTb[i] | ANIMBIT | CONDBIT | PWRBIT | BULLBIT | BURNBIT;
            }
        }
    }
}

void MicropolisEngine::doZoneScan(int16_t x, int16_t y) {
    uint16_t tile = map[y][x];
    uint16_t tid = tile & TILE_MASK;
    bool powered = (tile & PWRBIT) != 0;
    int subX = x >> 3;
    int subY = y >> 3;

    if (powered) {
        scanPoweredZoneCount++;
    } else {
        scanUnpoweredZoneCount++;
    }

    // 1. Residential Zone Center (Canonical Micropolis zone.cpp doResidential + doHospChur)
    if (isResidential(tile)) {
        doResidential(x, y, powered);
        return;
    }

    // 2. Commercial Zone Center (Canonical Micropolis zone.cpp doCommercial)
    if (isCommercial(tile)) {
        doCommercial(x, y, powered);
        return;
    }

    // 3. Industrial Zone Center (Canonical Micropolis zone.cpp doIndustrial)
    if (isIndustrial(tile)) {
        doIndustrial(x, y, powered);
        return;
    }

    // 4. Coal Power Plant (smoke animation; pollution handled by doPollutionScan)
    if (tid == POWERPLANT || tid == COALBASE) {
        setCoalSmoke(x, y);
        return;
    }

    // 5. Airport Radar Animation & Aircraft Spawning (exact Micropolis DoSPZone behavior)
    if (tid == AIRPORT || tid == AIRPORTBASE) {
        if (x + 1 < WORLD_X && y - 1 >= 0) {
            uint16_t radarRaw = map[y - 1][x + 1];
            uint16_t radarTid = radarRaw & TILE_MASK;
            if (powered) {
                if ((radarRaw & ANIMBIT) == 0 || radarTid < RADAR0 || radarTid > LASTRADAR) {
                    map[y - 1][x + 1] = RADAR | ANIMBIT | CONDBIT | PWRBIT | BULLBIT | BURNBIT;
                }
            } else {
                map[y - 1][x + 1] = RADAR | CONDBIT | BULLBIT | BURNBIT;
            }
        }
        if (powered) {
            scanAirportPop++;
            if (simRandom(8) == 0) generatePlane(x, y);
            if (simRandom(12) == 0) generateCopter(x, y);
        }
        return;
    }

    // 5b. Seaport Census & Ship Spawning
    if (tid == PORT || tid == PORTBASE) {
        if (powered) {
            scanSeaportPop++;
            if (simRandom(10) == 0) {
                generateShip();
            }
        }
        return;
    }

    // 6. Stadium Census & Football Game Animation (exact Micropolis s_sim.c DoSPZone behavior)
    // Use (cityTime >> 4) so the tick increments once per full 16-phase simulation cycle
    if (tid == STADIUM) {
        if (powered) {
            scanStadiumPop++;
        }
        if (powered && ((((stats.cityTime >> 4) + x + y) & 31) == 0)) {
            placeZone(x, y, 4, 4, FULLSTADIUM);
            for (int dy = -1; dy <= 2; dy++) {
                for (int dx = -1; dx <= 2; dx++) {
                    int nx = x + dx;
                    int ny = y + dy;
                    if (nx >= 0 && nx < WORLD_X && ny >= 0 && ny < WORLD_Y) {
                        map[ny][nx] |= PWRBIT;
                    }
                }
            }
            if (x + 1 < WORLD_X) {
                map[y][x + 1] = FOOTBALLGAME1 | ANIMBIT | CONDBIT | PWRBIT | BULLBIT | BURNBIT;
                if (y + 1 < WORLD_Y) {
                    map[y + 1][x + 1] = FOOTBALLGAME2 | ANIMBIT | CONDBIT | PWRBIT | BULLBIT | BURNBIT;
                }
            }
        }
        return;
    }
    if (tid == FULLSTADIUM) {
        if (powered) {
            scanStadiumPop++;
        }
        if (!powered || ((((stats.cityTime >> 4) + x + y) & 7) == 0)) {
            placeZone(x, y, 4, 4, STADIUM);
            if (powered) {
                for (int dy = -1; dy <= 2; dy++) {
                    for (int dx = -1; dx <= 2; dx++) {
                        int nx = x + dx;
                        int ny = y + dy;
                        if (nx >= 0 && nx < WORLD_X && ny >= 0 && ny < WORLD_Y) {
                            map[ny][nx] |= PWRBIT;
                        }
                    }
                }
            }
        }
        return;
    }

    // 7. Fire Station & Police Station Influences
    if (tid == FIRESTATION || tid == FIRESTBASE) {
        scanFireStationPop++;
        return;
    }
    if (tid == POLICESTATION || tid == POLICESTBASE) {
        scanPoliceStationPop++;
        return;
    }
}

// -----------------------------------------------------------------------------
// Map Slice Scanner (1/8th of map per tick)
// -----------------------------------------------------------------------------
void MicropolisEngine::mapScan(int16_t startX, int16_t endX) {
    for (int y = 0; y < WORLD_Y; y++) {
        for (int x = startX; x < endX; x++) {
            uint16_t tile = map[y][x];
            uint16_t tid = tile & TILE_MASK;
            if (tile & ZONEBIT) {
                doZoneScan(x, y);
            } else if (isRoad(tile)) {
                scanRoadTotal++;
                doRoad(x, y);
                if (simRandom(128) == 0) {
                    generateBus(x, y);
                }
            } else if (isRail(tile)) {
                scanRailTotal++;
                doRail(x, y);
                if (simRandom(64) == 0) {
                    generateTrain(x, y);
                }
            } else if (tid >= FIREBASE && tid <= LASTFIRE) {
                scanFirePop++;
                if (simRandom(4) == 0) {
                    doFire(x, y);
                }
            }
        }
    }
}

// -----------------------------------------------------------------------------
// Traffic & Overlay Decay Simulation
// -----------------------------------------------------------------------------
void MicropolisEngine::doTraffic() {
    decTrafficMap();

    for (int sy = 0; sy <= SUB_Y; sy++) {
        for (int sx = 0; sx <= SUB_X; sx++) {
            if (rateOGMem[sy][sx] > 0) rateOGMem[sy][sx] -= 1;
            else if (rateOGMem[sy][sx] < 0) rateOGMem[sy][sx] += 1;
        }
    }
}

// -----------------------------------------------------------------------------
// Tax Collection & Annual Budget (Canonical Micropolis s_sim.c / budget.cpp)
// -----------------------------------------------------------------------------
void MicropolisEngine::computeTaxAndFunds() {
    static const float kRLevels[3] = { 0.7f, 0.9f, 1.2f };
    static const float kFLevels[3] = { 1.4f, 1.2f, 0.8f };

    int gameLevel = miscHis[15];
    if (gameLevel < 0) gameLevel = 0;
    if (gameLevel > 2) gameLevel = 2;

    int32_t normPop = (stats.resPop >> 3) + stats.comPop + stats.indPop;
    float lv = (landValueAverage > 0) ? (float)landValueAverage : 128.0f;

    taxFund = (int32_t)(((float)normPop * lv / 120.0f) *
                        (float)stats.cityTax * kFLevels[gameLevel]);
    if (taxFund < 0) taxFund = 0;

    roadFund   = (int32_t)((float)(roadTotal + (railTotal * 2)) * kRLevels[gameLevel]);
    fireFund   = (int32_t)fireStationPop * 100;
    policeFund = (int32_t)policeStationPop * 100;
}

void MicropolisEngine::updateFundEffects() {
    if (roadFund > 0) {
        int32_t eff = (int32_t)(((int64_t)roadSpend * 32) / roadFund);
        if (eff < 0) eff = 0;
        if (eff > 32) eff = 32;
        roadEffect = (int16_t)eff;
    } else {
        roadEffect = 32;
    }

    if (policeFund > 0) {
        int32_t eff = (int32_t)(((int64_t)policeSpend * 1000) / policeFund);
        if (eff < 0) eff = 0;
        if (eff > 1000) eff = 1000;
        policeEffect = (int16_t)eff;
    } else {
        policeEffect = 1000;
    }

    if (fireFund > 0) {
        int32_t eff = (int32_t)(((int64_t)fireSpend * 1000) / fireFund);
        if (eff < 0) eff = 0;
        if (eff > 1000) eff = 1000;
        fireEffect = (int16_t)eff;
    } else {
        fireEffect = 1000;
    }
}

void MicropolisEngine::doBudgetNow(bool fromMenu) {
    int32_t fireInt   = (int32_t)(((int64_t)fireFund   * stats.firePercent)   / 100);
    int32_t policeInt = (int32_t)(((int64_t)policeFund * stats.policePercent) / 100);
    int32_t roadInt   = (int32_t)(((int64_t)roadFund   * stats.roadPercent)   / 100);
    int32_t total     = fireInt + policeInt + roadInt;
    int32_t yumDuckets = taxFund + stats.totalFunds;

    if (yumDuckets >= total) {
        fireSpend = fireInt;
        policeSpend = policeInt;
        roadSpend = roadInt;
        if (!fromMenu) {
            stats.totalFunds = yumDuckets - total;
        }
    } else {
        // Canonical Micropolis shortfall priority: 1. Fire -> 2. Police -> 3. Road
        int32_t avail = (yumDuckets > 0) ? yumDuckets : 0;

        if (avail >= fireInt) {
            fireSpend = fireInt;
            avail -= fireInt;
        } else {
            fireSpend = avail;
            avail = 0;
            if (!fromMenu && fireFund > 0) {
                stats.firePercent = (int16_t)((fireSpend * 100) / fireFund);
            }
        }

        if (avail >= policeInt) {
            policeSpend = policeInt;
            avail -= policeInt;
        } else {
            policeSpend = avail;
            avail = 0;
            if (!fromMenu && policeFund > 0) {
                stats.policePercent = (int16_t)((policeSpend * 100) / policeFund);
            }
        }

        if (avail >= roadInt) {
            roadSpend = roadInt;
            avail -= roadInt;
        } else {
            roadSpend = avail;
            avail = 0;
            if (!fromMenu && roadFund > 0) {
                stats.roadPercent = (int16_t)((roadSpend * 100) / roadFund);
            }
        }

        if (!fromMenu) {
            stats.totalFunds = avail;
            sendMessage(MESSAGE_NO_MONEY, -1, -1, true, true);
        }
    }

    if (!fromMenu) {
        // Record annual cash flow into canonical moneyHis[240] (centered at 128)
        int32_t cashFlow = taxFund - (fireSpend + policeSpend + roadSpend);
        int32_t histVal = 128 + (cashFlow / 10);
        if (histVal < 0) histVal = 0;
        if (histVal > 255) histVal = 255;
        for (int i = HISTORY_LEN - 1; i > 0; i--) {
            moneyHis[i] = moneyHis[i - 1];
        }
        moneyHis[0] = (uint16_t)histVal;
        budgetPending = false;
    }

    updateFundEffects();
}

void MicropolisEngine::collectTax() {
    computeTaxAndFunds();

    // Canonical Micropolis s_sim.c CollectTax():
    // Do not deduct maintenance or trigger budget while normalized population is 0
    int32_t normPop = (stats.resPop >> 3) + stats.comPop + stats.indPop;
    if (normPop <= 0) {
        roadSpend = 0;
        fireSpend = 0;
        policeSpend = 0;
        roadEffect = 32;
        policeEffect = 1000;
        fireEffect = 1000;
        return;
    }

    if (autoBudget) {
        doBudgetNow(false);
    } else {
        // Preview spend & pause until user confirms via Budget modal
        doBudgetNow(true);
        budgetPending = true;
    }
}

// -----------------------------------------------------------------------------
// Evaluation & City Scoring
// -----------------------------------------------------------------------------
void MicropolisEngine::evalCity() {
    // Canonical Micropolis city population formula
    stats.totalPop = (stats.resPop + stats.comPop * 8 + stats.indPop * 8) * 20;

    int32_t score = 500;
    score += (stats.totalPop / 200);
    score -= (stats.cityTax - 7) * 20;
    score -= (pollutionAverage / 2);
    score -= (crimeAverage / 2);
    int32_t firePenalty = (int32_t)firePop * 5;
    if (firePenalty > 100) firePenalty = 100;
    score -= firePenalty;
    if (score < 0) score = 0;
    if (score > 1000) score = 1000;
    stats.cityScore = (int16_t)score;

    if (stats.totalPop < 2000) stats.cityClass = 0;       // Village
    else if (stats.totalPop < 10000) stats.cityClass = 1; // Town
    else if (stats.totalPop < 50000) stats.cityClass = 2; // City
    else if (stats.totalPop < 100000) stats.cityClass = 3; // Capital
    else if (stats.totalPop < 500000) stats.cityClass = 4; // Metropolis
    else stats.cityClass = 5;                              // Megalopolis
}

// -----------------------------------------------------------------------------
// Simulation Tick Step (FreeRTOS friendly fractional execution)
// -----------------------------------------------------------------------------
void MicropolisEngine::simulateStep() {
    stats.cityTime++;

    switch (stepPhase) {
        case 0:
            scanResPop = 0;
            scanComPop = 0;
            scanIndPop = 0;
            scanResZonePop = 0;
            scanComZonePop = 0;
            scanIndZonePop = 0;
            scanHospitalPop = 0;
            scanChurchPop = 0;
            scanStadiumPop = 0;
            scanSeaportPop = 0;
            scanAirportPop = 0;
            scanRoadTotal = 0;
            scanRailTotal = 0;
            scanFireStationPop = 0;
            scanPoliceStationPop = 0;
            scanFirePop = 0;
            scanPoweredZoneCount = 0;
            scanUnpoweredZoneCount = 0;
            mapScan(0, 1 * WORLD_X / 8);
            break;
        case 1: mapScan(1 * WORLD_X / 8, 2 * WORLD_X / 8); break;
        case 2: mapScan(2 * WORLD_X / 8, 3 * WORLD_X / 8); break;
        case 3: mapScan(3 * WORLD_X / 8, 4 * WORLD_X / 8); break;
        case 4: mapScan(4 * WORLD_X / 8, 5 * WORLD_X / 8); break;
        case 5: mapScan(5 * WORLD_X / 8, 6 * WORLD_X / 8); break;
        case 6: mapScan(6 * WORLD_X / 8, 7 * WORLD_X / 8); break;
        case 7:
            mapScan(7 * WORLD_X / 8, WORLD_X);
            stats.resPop = scanResPop;
            stats.comPop = scanComPop;
            stats.indPop = scanIndPop;
            resZonePop = scanResZonePop;
            comZonePop = scanComZonePop;
            indZonePop = scanIndZonePop;
            hospitalPop = scanHospitalPop;
            churchPop = scanChurchPop;
            stadiumPop = scanStadiumPop;
            seaportPop = scanSeaportPop;
            airportPop = scanAirportPop;
            roadTotal = scanRoadTotal;
            railTotal = scanRailTotal;
            fireStationPop = scanFireStationPop;
            policeStationPop = scanPoliceStationPop;
            firePop = scanFirePop;
            poweredZoneCount = scanPoweredZoneCount;
            unpoweredZoneCount = scanUnpoweredZoneCount;
            {
                int32_t targetService = stats.resPop >> 8;
                if (hospitalPop < targetService)      needHospital = 1;
                else if (hospitalPop > targetService) needHospital = -1;
                else                                  needHospital = 0;

                if (churchPop < targetService)        needChurch = 1;
                else if (churchPop > targetService)   needChurch = -1;
                else                                  needChurch = 0;
            }
            break;
        case 8: doPowerScan(); break;
        case 9:
            doTraffic();
            doPollutionScan();
            updatePopDensity();
            updateLandValueAndComRate();
            doCrimeScan();
            doFireScan();
            break;
        case 10:
            updateValves();
            break;
        case 11: evalCity(); break;
        case 12:
            for (int i = HISTORY_LEN - 1; i > 0; i--) {
                resHis[i] = resHis[i - 1];
                comHis[i] = comHis[i - 1];
                indHis[i] = indHis[i - 1];
                crimeHis[i] = crimeHis[i - 1];
                pollutionHis[i] = pollutionHis[i - 1];
            }
            resHis[0] = (uint16_t)stats.resPop;
            comHis[0] = (uint16_t)stats.comPop;
            indHis[0] = (uint16_t)stats.indPop;
            crimeHis[0] = (uint16_t)crimeAverage;
            pollutionHis[0] = (uint16_t)pollutionAverage;
            break;
        case 13:
            // Rare natural disaster check (Monster or Tornado)
            if (stats.totalPop > 50 && simRandom(1500) == 0) {
                triggerRandomDisaster();
            }
            break;
        case 14:
            sendMessages();
            break;
        case 15:
            stats.month++;
            if (stats.month >= 12) {
                stats.month = 0;
                stats.year++;
                collectTax();
            }
            break;
        default: break;
    }

    stepPhase = (stepPhase + 1) & 15;
}

void MicropolisEngine::simulateMonth() {
    for (int i = 0; i < 16; i++) {
        simulateStep();
    }
}

// -----------------------------------------------------------------------------
// Tool Construction Helpers (Authentic Multi-tile Layout matching RepairZone)
// -----------------------------------------------------------------------------
bool MicropolisEngine::checkZoneBounds(int16_t x, int16_t y, int16_t w, int16_t h) const {
    int startY = -1;
    int endY = (h == 3) ? 1 : ((h == 4) ? 2 : 4);
    int startX = -1;
    int endX = (w == 3) ? 1 : ((w == 4) ? 2 : 4);

    if (x + startX < 0 || x + endX >= WORLD_X || y + startY < 0 || y + endY >= WORLD_Y) {
        return false;
    }
    for (int dy = startY; dy <= endY; dy++) {
        for (int dx = startX; dx <= endX; dx++) {
            uint16_t tid = map[y + dy][x + dx] & TILE_MASK;
            if (tid != DIRT) {
                return false;
            }
        }
    }
    return true;
}

void MicropolisEngine::placeZone(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t baseTile) {
    if (w == 3 && h == 3) {
        int cnt = 0;
        for (int dy = -1; dy <= 1; dy++) {
            for (int dx = -1; dx <= 1; dx++) {
                cnt++;
                int nx = x + dx;
                int ny = y + dy;
                if (nx >= 0 && nx < WORLD_X && ny >= 0 && ny < WORLD_Y) {
                    uint16_t tileId = baseTile - 5 + cnt;
                    uint16_t flags = BULLBIT | CONDBIT | BURNBIT;
                    if (dx == 0 && dy == 0) {
                        flags |= ZONEBIT;
                    }
                    map[ny][nx] = tileId | flags;
                }
            }
        }
    } else if (w == 4 && h == 4) {
        int cnt = 0;
        for (int dy = -1; dy <= 2; dy++) {
            for (int dx = -1; dx <= 2; dx++) {
                cnt++;
                int nx = x + dx;
                int ny = y + dy;
                if (nx >= 0 && nx < WORLD_X && ny >= 0 && ny < WORLD_Y) {
                    uint16_t tileId = baseTile - 6 + cnt;
                    uint16_t flags = BULLBIT | CONDBIT | BURNBIT;
                    if (dx == 0 && dy == 0) {
                        flags |= ZONEBIT;
                    }
                    map[ny][nx] = tileId | flags;
                }
            }
        }
    } else if (w == 6 && h == 6) {
        int cnt = 0;
        for (int dy = -1; dy <= 4; dy++) {
            for (int dx = -1; dx <= 4; dx++) {
                cnt++;
                int nx = x + dx;
                int ny = y + dy;
                if (nx >= 0 && nx < WORLD_X && ny >= 0 && ny < WORLD_Y) {
                    uint16_t tileId = baseTile - 8 + cnt;
                    uint16_t flags = BULLBIT | CONDBIT | BURNBIT;
                    if (dx == 0 && dy == 0) {
                        flags |= ZONEBIT;
                    }
                    map[ny][nx] = tileId | flags;
                }
            }
        }
    }
}

int32_t MicropolisEngine::getEffectiveToolCost(SimTool tool, int16_t x, int16_t y) const {
    int32_t cost = getToolCost(tool);
    if (x < 0 || x >= WORLD_X || y < 0 || y >= WORLD_Y) return cost;

    if (tool == TOOL_ROAD || tool == TOOL_POWERLINE || tool == TOOL_RAIL) {
        uint16_t raw = map[y][x];
        if (isWater(raw)) {
            return cost * 2;
        }
        if (isTree(raw) || isRubble(raw)) {
            return cost + 1; // Auto-bulldoze fee
        }
    } else if (tool == TOOL_PARK) {
        uint16_t raw = map[y][x];
        if (isTree(raw) || isRubble(raw)) {
            return cost + 1; // Auto-bulldoze fee
        }
    }
    return cost;
}

void MicropolisEngine::bulldozeTile(int16_t x, int16_t y) {
    if (x < 0 || x >= WORLD_X || y < 0 || y >= WORLD_Y) return;
    if (isWaterBridge(map[y][x])) {
        map[y][x] = RIVER;
    } else {
        map[y][x] = DIRT | BULLBIT;
    }
    fixAdjacentConnections(x, y);
}

void MicropolisEngine::clearUndo() {
    undoFunds = 0;
    undoAvailable = false;
}

bool MicropolisEngine::canUndo() const {
    return undoAvailable;
}

void MicropolisEngine::backupUndoState() {
    memcpy(undoMap, map, sizeof(map));
    undoFunds = stats.totalFunds;
    undoAvailable = true;
}

bool MicropolisEngine::undoLastAction() {
    if (!undoAvailable) return false;

    memcpy(map, undoMap, sizeof(map));
    stats.totalFunds = undoFunds;
    clearUndo();
    doPowerScan();
    return true;
}

bool MicropolisEngine::canBuild(SimTool tool, int16_t x, int16_t y) const {
    if (tool == TOOL_UNDO) return canUndo();
    if (x < 0 || x >= WORLD_X || y < 0 || y >= WORLD_Y) return false;
    int32_t cost = getEffectiveToolCost(tool, x, y);
    if (stats.totalFunds < cost) return false;

    uint16_t raw = map[y][x];
    uint16_t tid = raw & TILE_MASK;

    switch (tool) {
        case TOOL_BULLDOZER:
            return (raw & BULLBIT) != 0 && tid != DIRT;
        case TOOL_ROAD:
            return tid == DIRT || isTree(raw) || isRubble(raw) || isWater(raw) ||
                   tid == LHPOWER || tid == LVPOWER ||
                   tid == LHRAIL || tid == LVRAIL;
        case TOOL_POWERLINE: {
            uint16_t normRoad = neutralizeRoad(tid);
            return tid == DIRT || isTree(raw) || isRubble(raw) || isWater(raw) ||
                   normRoad == ROADS || normRoad == ROADS2 ||
                   tid == LHRAIL || tid == LVRAIL;
        }
        case TOOL_RAIL: {
            uint16_t normRoad = neutralizeRoad(tid);
            return tid == DIRT || isTree(raw) || isRubble(raw) || isWater(raw) ||
                   normRoad == ROADS || normRoad == ROADS2 ||
                   tid == LHPOWER || tid == LVPOWER;
        }
        case TOOL_PARK:
            return tid == DIRT || isTree(raw) || isRubble(raw);
        case TOOL_RESIDENTIAL:
        case TOOL_COMMERCIAL:
        case TOOL_INDUSTRIAL:
        case TOOL_POLICE:
        case TOOL_FIRE:
            return checkZoneBounds(x, y, 3, 3);
        case TOOL_COAL_POWER:
        case TOOL_NUCLEAR_POWER:
        case TOOL_STADIUM:
        case TOOL_SEAPORT:
            return checkZoneBounds(x, y, 4, 4);
        case TOOL_AIRPORT:
            return checkZoneBounds(x, y, 6, 6);
        default:
            return false;
    }
}

bool MicropolisEngine::buildTool(SimTool tool, int16_t x, int16_t y) {
    if (tool == TOOL_UNDO) return undoLastAction();
    if (!canBuild(tool, x, y)) return false;
    int32_t cost = getEffectiveToolCost(tool, x, y);
    backupUndoState();

    switch (tool) {
        case TOOL_BULLDOZER:
            bulldozeTile(x, y);
            break;
        case TOOL_ROAD: {
            uint16_t curRaw = map[y][x];
            uint16_t curTid = curRaw & TILE_MASK;
            if (isWater(curRaw)) {
                bool adjH = (x > 0 && roadConnectsHorizontal(map[y][x - 1])) ||
                            (x < WORLD_X - 1 && roadConnectsHorizontal(map[y][x + 1]));
                bool adjV = (y > 0 && roadConnectsVertical(map[y - 1][x])) ||
                            (y < WORLD_Y - 1 && roadConnectsVertical(map[y + 1][x]));
                bool isHoriz;
                if (adjH != adjV) {
                    isHoriz = adjH;
                } else {
                    bool bankH = (x > 0 && !isWater(map[y][x - 1])) ||
                                 (x < WORLD_X - 1 && !isWater(map[y][x + 1]));
                    bool bankV = (y > 0 && !isWater(map[y - 1][x])) ||
                                 (y < WORLD_Y - 1 && !isWater(map[y + 1][x]));
                    isHoriz = bankH || !bankV;
                }
                map[y][x] = (isHoriz ? HBRIDGE : VBRIDGE) | BULLBIT;
            } else if (curTid == LVPOWER) {
                map[y][x] = HROADPOWER | BULLBIT | CONDBIT;
            } else if (curTid == LHPOWER) {
                map[y][x] = VROADPOWER | BULLBIT | CONDBIT;
            } else if (curTid == LHRAIL) {
                map[y][x] = HRAILROAD | BULLBIT;
            } else if (curTid == LVRAIL) {
                map[y][x] = VRAILROAD | BULLBIT;
            } else {
                map[y][x] = ROADS | BULLBIT;
            }
            fixAdjacentConnections(x, y);
            break;
        }
        case TOOL_POWERLINE: {
            uint16_t curRaw = map[y][x];
            uint16_t curTid = curRaw & TILE_MASK;
            uint16_t normRoad = neutralizeRoad(curTid);
            if (isWater(curRaw)) {
                bool adjH = (x > 0 && wireConnectsHorizontal(map[y][x - 1])) ||
                            (x < WORLD_X - 1 && wireConnectsHorizontal(map[y][x + 1]));
                bool adjV = (y > 0 && wireConnectsVertical(map[y - 1][x])) ||
                            (y < WORLD_Y - 1 && wireConnectsVertical(map[y + 1][x]));
                bool isHoriz;
                if (adjH != adjV) {
                    isHoriz = adjH;
                } else {
                    bool bankH = (x > 0 && !isWater(map[y][x - 1])) ||
                                 (x < WORLD_X - 1 && !isWater(map[y][x + 1]));
                    bool bankV = (y > 0 && !isWater(map[y - 1][x])) ||
                                 (y < WORLD_Y - 1 && !isWater(map[y + 1][x]));
                    isHoriz = bankH || !bankV;
                }
                map[y][x] = (isHoriz ? HPOWER : VPOWER) | BULLBIT | CONDBIT;
            } else if (normRoad == ROADS) {
                map[y][x] = HROADPOWER | BULLBIT | CONDBIT;
            } else if (normRoad == ROADS2) {
                map[y][x] = VROADPOWER | BULLBIT | CONDBIT;
            } else if (curTid == LHRAIL) {
                map[y][x] = RAILHPOWERV | BULLBIT | CONDBIT;
            } else if (curTid == LVRAIL) {
                map[y][x] = RAILVPOWERH | BULLBIT | CONDBIT;
            } else {
                map[y][x] = LHPOWER | BULLBIT | CONDBIT;
            }
            fixAdjacentConnections(x, y);
            break;
        }
        case TOOL_RAIL: {
            uint16_t curRaw = map[y][x];
            uint16_t curTid = curRaw & TILE_MASK;
            uint16_t normRoad = neutralizeRoad(curTid);
            if (isWater(curRaw)) {
                bool adjH = (x > 0 && railConnectsHorizontal(map[y][x - 1])) ||
                            (x < WORLD_X - 1 && railConnectsHorizontal(map[y][x + 1]));
                bool adjV = (y > 0 && railConnectsVertical(map[y - 1][x])) ||
                            (y < WORLD_Y - 1 && railConnectsVertical(map[y + 1][x]));
                bool isHoriz;
                if (adjH != adjV) {
                    isHoriz = adjH;
                } else {
                    bool bankH = (x > 0 && !isWater(map[y][x - 1])) ||
                                 (x < WORLD_X - 1 && !isWater(map[y][x + 1]));
                    bool bankV = (y > 0 && !isWater(map[y - 1][x])) ||
                                 (y < WORLD_Y - 1 && !isWater(map[y + 1][x]));
                    isHoriz = bankH || !bankV;
                }
                map[y][x] = (isHoriz ? HRAIL : VRAIL) | BULLBIT;
            } else if (normRoad == ROADS) {
                map[y][x] = VRAILROAD | BULLBIT;
            } else if (normRoad == ROADS2) {
                map[y][x] = HRAILROAD | BULLBIT;
            } else if (curTid == LVPOWER) {
                map[y][x] = RAILHPOWERV | BULLBIT | CONDBIT;
            } else if (curTid == LHPOWER) {
                map[y][x] = RAILVPOWERH | BULLBIT | CONDBIT;
            } else {
                map[y][x] = LHRAIL | BULLBIT;
            }
            fixAdjacentConnections(x, y);
            break;
        }
        case TOOL_PARK: {
            uint32_t r = simRandom(5);
            if (r == 4) {
                map[y][x] = FOUNTAIN | BULLBIT | BURNBIT | ANIMBIT;
            } else {
                map[y][x] = (WOODS2 + r) | BULLBIT | BURNBIT;
            }
            break;
        }
        case TOOL_RESIDENTIAL:
            placeZone(x, y, 3, 3, FREEZ);
            connectZonePerimeterWires(x, y, 3, 3);
            break;
        case TOOL_COMMERCIAL:
            placeZone(x, y, 3, 3, COMCLR);
            connectZonePerimeterWires(x, y, 3, 3);
            break;
        case TOOL_INDUSTRIAL:
            placeZone(x, y, 3, 3, INDCLR);
            connectZonePerimeterWires(x, y, 3, 3);
            break;
        case TOOL_POLICE:
            placeZone(x, y, 3, 3, POLICESTATION);
            connectZonePerimeterWires(x, y, 3, 3);
            break;
        case TOOL_FIRE:
            placeZone(x, y, 3, 3, FIRESTATION);
            connectZonePerimeterWires(x, y, 3, 3);
            break;
        case TOOL_COAL_POWER:
            placeZone(x, y, 4, 4, POWERPLANT);
            setCoalSmoke(x, y);
            connectZonePerimeterWires(x, y, 4, 4);
            break;
        case TOOL_NUCLEAR_POWER:
            placeZone(x, y, 4, 4, NUCLEAR);
            connectZonePerimeterWires(x, y, 4, 4);
            break;
        case TOOL_STADIUM:
            placeZone(x, y, 4, 4, STADIUM);
            connectZonePerimeterWires(x, y, 4, 4);
            break;
        case TOOL_SEAPORT:
            placeZone(x, y, 4, 4, PORT);
            connectZonePerimeterWires(x, y, 4, 4);
            break;
        case TOOL_AIRPORT:
            placeZone(x, y, 6, 6, AIRPORT);
            connectZonePerimeterWires(x, y, 6, 6);
            break;
        default:
            return false;
    }

    stats.totalFunds -= cost;
    doPowerScan();
    if (tool == TOOL_FIRE || tool == TOOL_BULLDOZER) {
        doFireScan();
    }
    if (tool == TOOL_POLICE || tool == TOOL_BULLDOZER) {
        doCrimeScan();
    }
    return true;
}
