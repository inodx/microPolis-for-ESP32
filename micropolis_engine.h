#pragma once

#include "micropolis_defs.h"
#include <FS.h>
#include <string.h>

// =============================================================================
// Micropolis Engine for ESP32
// Lightweight, pure C++ standalone simulation core (Decoupled from X11/Tk)
// Designed to run comfortably within 60KB RAM on ESP32 / ESP32-S3
// =============================================================================

class MicropolisEngine {
public:
    MicropolisEngine();
    ~MicropolisEngine();

    // Initialization & Lifecycle
    void initNewCity(uint32_t seed = 12345);
    void reset();

    // Simulation Execution (FreeRTOS compatible)
    // simulateStep() executes 1 of 16 fractional phases to distribute CPU load
    void simulateStep();
    void simulateMonth();

    // Tile Animation (from Micropolis animate.cpp)
    void animateTiles();
    static uint16_t getNextAnimTile(uint16_t tileId);

    // Dynamic Sprites (from Micropolis sprite.cpp)
    void moveObjects();
    void clearSprites();
    SimSprite* getSprite(SpriteType type);
    const SimSprite* getSprites() const { return sprites; }
    static constexpr int getMaxSprites() { return MAX_SPRITES; }
    bool hasActiveSprites() const;

    void generateTrain(int16_t tileX, int16_t tileY);
    void generateBus(int16_t tileX, int16_t tileY);
    void generateShip();
    void generatePlane(int16_t tileX, int16_t tileY);
    void generateCopter(int16_t tileX, int16_t tileY);
    void makeMonster();
    void makeTornado();
    void makeExplosion(int16_t tileX, int16_t tileY);
    void makeExplosionAt(int16_t px, int16_t py);
    void setFire();
    void triggerRandomDisaster();

    // Traffic Map & Simulation (from Micropolis traffic.cpp)
    int makeTraffic(int16_t x, int16_t y, ZoneType source);
    void decTrafficMap();

    inline uint8_t getTrafficDensity(int16_t x, int16_t y) const {
        if (x < 0 || x >= WORLD_X || y < 0 || y >= WORLD_Y) return 0;
        return trafficDensityMap[y >> 1][x >> 1];
    }

    inline uint8_t getPollutionDensity(int16_t x, int16_t y) const {
        if (x < 0 || x >= WORLD_X || y < 0 || y >= WORLD_Y) return 0;
        return pollutionDensityMap[y >> 1][x >> 1];
    }

    inline uint8_t getCrimeDensity(int16_t x, int16_t y) const {
        if (x < 0 || x >= WORLD_X || y < 0 || y >= WORLD_Y) return 0;
        return crimeRateMap[y >> 1][x >> 1];
    }

    inline uint8_t getPoliceCoverage(int16_t x, int16_t y) const {
        if (x < 0 || x >= WORLD_X || y < 0 || y >= WORLD_Y) return 0;
        return policeMap[y >> 3][x >> 3];
    }

    inline uint8_t getFireCoverage(int16_t x, int16_t y) const {
        if (x < 0 || x >= WORLD_X || y < 0 || y >= WORLD_Y) return 0;
        return fireStMap[y >> 3][x >> 3];
    }

    int16_t getPollutionAverage() const { return pollutionAverage; }
    int16_t getCrimeAverage() const { return crimeAverage; }
    int16_t getFirePop() const { return firePop; }

    const uint8_t* getTrafficMapBuffer() const { return &trafficDensityMap[0][0]; }

    // Tool Building & Interaction
    bool buildTool(SimTool tool, int16_t x, int16_t y);
    bool canBuild(SimTool tool, int16_t x, int16_t y) const;
    bool canUndo() const;
    bool undoLastAction();
    void clearUndo();

    // Tile and Map Access
    inline uint16_t getTileRaw(int16_t x, int16_t y) const {
        if (x < 0 || x >= WORLD_X || y < 0 || y >= WORLD_Y) return TILE_DIRT;
        return map[y][x];
    }
    
    inline uint16_t getTileId(int16_t x, int16_t y) const {
        return getTileRaw(x, y) & TILE_MASK;
    }

    inline bool isPowered(int16_t x, int16_t y) const {
        return (getTileRaw(x, y) & PWRBIT) != 0;
    }

    inline bool isZoneCenter(int16_t x, int16_t y) const {
        return (getTileRaw(x, y) & ZONEBIT) != 0;
    }

    // Direct access to map buffer (for high-speed frame rendering / DMA transfer)
    const uint16_t* getRawMapBuffer() const { return &map[0][0]; }

    // State, Stats & Policy
    const CityStats& getStats() const { return stats; }
    void setTaxRate(int16_t taxRate);
    void setBudget(int16_t road, int16_t police, int16_t fire);
    BudgetSummary getBudgetSummary() const;
    bool getAutoBudget() const { return autoBudget; }
    void setAutoBudget(bool enabled);
    bool isBudgetPending() const { return budgetPending; }
    void previewBudget();
    void commitPendingBudget();
    int16_t getSimSpeed() const { return simSpeed; }
    void setSimSpeed(int16_t speed);

    // Messaging Subsystem (from Micropolis message.cpp)
    void setMessageCallback(MessageCallback cb) { messageCallback = cb; }
    static const char* getMessageText(MessageNumber mesgNum);
    void sendMessage(MessageNumber mesgNum, int16_t x = -1, int16_t y = -1,
                     bool picture = false, bool important = false);
    void sendMessages();

    // Save & Load (Original Micropolis .cty format via fs::FS)
    bool saveCity(fs::FS& fs, const char* path);
    bool loadCity(fs::FS& fs, const char* path);

    // Random Number Generator (64-bit LCG PRNG for reproducible terrain & gameplay)
    void seedRandom(uint32_t seed);
    uint32_t simRandom(uint32_t max);
    int16_t  simRandom16Signed();

private:
    // Core Simulation Grids
    uint16_t map[WORLD_Y][WORLD_X];                    // 120 x 100 x 2 = 24,000 bytes
    uint8_t  trafficDensityMap[WORLD_Y_2][WORLD_X_2];  // 60 x 50 x 1 = 3,000 bytes (2x2 resolution)
    uint8_t  pollutionDensityMap[WORLD_Y_2][WORLD_X_2];// 60 x 50 x 1 = 3,000 bytes (2x2 resolution)
    uint8_t  crimeRateMap[WORLD_Y_2][WORLD_X_2];       // 60 x 50 x 1 = 3,000 bytes (2x2 resolution)

    // Sub-Resolution Overlays (15 x 13 blocks = ~200 bytes each)
    uint8_t  landValueMem[SUB_Y + 1][SUB_X + 1];
    uint8_t  popDensityMem[SUB_Y + 1][SUB_X + 1];
    uint8_t  fireStMap[SUB_Y + 1][SUB_X + 1];
    uint8_t  policeMap[SUB_Y + 1][SUB_X + 1];
    int16_t  rateOGMem[SUB_Y + 1][SUB_X + 1];        // Rate of Growth (-200..+200)
    int16_t  comRateMap[SUB_Y + 1][SUB_X + 1];       // Commercial city-center distance rating (-64..+64)

    // Census & History (6 x 240 x 2 = 2,880 bytes + miscHis 240 bytes)
    uint16_t resHis[HISTORY_LEN];
    uint16_t comHis[HISTORY_LEN];
    uint16_t indHis[HISTORY_LEN];
    uint16_t moneyHis[HISTORY_LEN];
    uint16_t crimeHis[HISTORY_LEN];
    uint16_t pollutionHis[HISTORY_LEN];
    int16_t  miscHis[MISC_HISTORY_LEN];

    // Internal State
    CityStats stats;
    int16_t   simSpeed;                              // Micropolis speed (0=Pause, 1=Slow, 2=Norm, 3=Fast)
    uint64_t  prngSeed;
    uint8_t   stepPhase;                             // 0..15 fractional step
    int16_t   powerPlants[128][2];                   // Coordinates of power plants for BFS
    int16_t   powerPlantCount;
    int16_t   resZonePop;                            // Active residential zone count
    int16_t   indZonePop;                            // Active industrial zone count
    int16_t   comZonePop;                            // Active commercial zone count
    int16_t   hospitalPop;                           // Active hospital count
    int16_t   churchPop;                             // Active church count
    int16_t   stadiumPop;                            // Active powered stadium count
    int16_t   seaportPop;                            // Active powered seaport count
    int16_t   airportPop;                            // Active powered airport count
    int32_t   scanResPop;                            // Per-cycle residential population accumulator
    int32_t   scanComPop;                            // Per-cycle commercial population accumulator
    int32_t   scanIndPop;                            // Per-cycle industrial population accumulator
    int16_t   scanResZonePop;                        // Per-cycle residential zone accumulator
    int16_t   scanComZonePop;                        // Per-cycle commercial zone accumulator
    int16_t   scanIndZonePop;                        // Per-cycle industrial zone accumulator
    int16_t   scanHospitalPop;                       // Per-cycle hospital accumulator
    int16_t   scanChurchPop;                         // Per-cycle church accumulator
    int16_t   scanStadiumPop;                        // Per-cycle powered stadium accumulator
    int16_t   scanSeaportPop;                        // Per-cycle powered seaport accumulator
    int16_t   scanAirportPop;                        // Per-cycle powered airport accumulator
    int8_t    needHospital;                          // Hospital demand (-1=excess, 0=ok, +1=needed)
    int8_t    needChurch;                            // Church demand   (-1=excess, 0=ok, +1=needed)
    int16_t   cityCenterX;                           // Weighted center of mass X (tiles)
    int16_t   cityCenterY;                           // Weighted center of mass Y (tiles)
    MessageCallback messageCallback;                 // Optional callback for advisor/event messages
    int32_t   roadTotal;                             // Active road tile count
    int32_t   railTotal;                             // Active rail tile count
    int16_t   fireStationPop;                        // Active fire station count
    int16_t   policeStationPop;                      // Active police station count
    int16_t   firePop;                               // Active fire tile count
    int16_t   poweredZoneCount;                      // Powered zone centers in last scan
    int16_t   unpoweredZoneCount;                    // Unpowered zone centers in last scan
    int32_t   scanRoadTotal;                         // Per-cycle road tile accumulator
    int32_t   scanRailTotal;                         // Per-cycle rail tile accumulator
    int16_t   scanFireStationPop;                    // Per-cycle fire station accumulator
    int16_t   scanPoliceStationPop;                  // Per-cycle police station accumulator
    int16_t   scanFirePop;                           // Per-cycle active fire tile accumulator
    int16_t   scanPoweredZoneCount;                  // Per-cycle powered zone accumulator
    int16_t   scanUnpoweredZoneCount;                // Per-cycle unpowered zone accumulator
    int16_t   pollutionAverage;                      // Average pollution density (0..255)
    int16_t   pollutionMaxX;                         // World tile X of highest pollution hotspot
    int16_t   pollutionMaxY;                         // World tile Y of highest pollution hotspot
    int16_t   crimeAverage;                          // Average crime density (0..255)
    int16_t   crimeMaxX;                             // World tile X of highest crime hotspot
    int16_t   crimeMaxY;                             // World tile Y of highest crime hotspot
    int16_t   landValueAverage;                      // Average land value (0..255)
    int32_t   cityPopLast;                           // Previous population for checkGrowth()
    int16_t   categoryLast;                          // Previous city class milestone (0..5)
    bool      prevPowerShortage;                     // Edge-trigger tracker for power shortage msg

    // Canonical Budget & Funding Effects (budget.cpp / s_sim.c)
    int32_t   taxFund;
    int32_t   roadFund;
    int32_t   fireFund;
    int32_t   policeFund;
    int32_t   roadSpend;
    int32_t   fireSpend;
    int32_t   policeSpend;
    int16_t   roadEffect;                            // 0..32 (32 = 100%)
    int16_t   fireEffect;                            // 0..1000 (1000 = 100%)
    int16_t   policeEffect;                          // 0..1000 (1000 = 100%)
    bool      autoBudget;
    bool      budgetPending;

    // Simulation Submodules
    void generateTerrain(uint32_t seed);
    void mapScan(int16_t startX, int16_t endX);
    void doPowerScan();
    void doZoneScan(int16_t x, int16_t y);
    void checkGrowth();
    static int16_t getPollutionValue(uint16_t tid);
    void doPollutionScan();
    void doCrimeScan();
    void doFireScan();
    void doFire(int16_t x, int16_t y);
    void fireZone(int16_t x, int16_t y, uint16_t tile);
    void updatePopDensity();
    void updateLandValueAndComRate();
    int16_t getLandPollutionValue(int16_t x, int16_t y) const;
    int16_t doFreePop(int16_t x, int16_t y) const;
    static int16_t getResZonePop(uint16_t tid);
    int16_t evalRes(int16_t x, int16_t y, int traf) const;
    int16_t evalLot(int16_t x, int16_t y) const;
    void buildHouse(int16_t x, int16_t y, int16_t value, bool zonePower);
    void resPlop(int16_t x, int16_t y, int16_t den, int16_t value, bool zonePower);
    void doResIn(int16_t x, int16_t y, int16_t pop, int16_t value, bool zonePower);
    void doResOut(int16_t x, int16_t y, int16_t pop, int16_t value, bool zonePower);
    void makeHospital(int16_t x, int16_t y, bool zonePower);
    void doHospChur(int16_t x, int16_t y, bool zonePower);
    void doResidential(int16_t x, int16_t y, bool zonePower);
    static int16_t getComZonePop(uint16_t tid);
    int16_t evalCom(int16_t x, int16_t y, int traf) const;
    void comPlop(int16_t x, int16_t y, int16_t den, int16_t value, bool zonePower);
    void doComIn(int16_t x, int16_t y, int16_t pop, int16_t value, bool zonePower);
    void doComOut(int16_t x, int16_t y, int16_t pop, int16_t value, bool zonePower);
    void doCommercial(int16_t x, int16_t y, bool zonePower);
    static int16_t getIndZonePop(uint16_t tid);
    static int16_t evalInd(int traf);
    void indPlop(int16_t x, int16_t y, int16_t den, int16_t value, bool zonePower);
    void doIndIn(int16_t x, int16_t y, int16_t pop, int16_t value, bool zonePower);
    void doIndOut(int16_t x, int16_t y, int16_t pop, int16_t value, bool zonePower);
    void doIndustrial(int16_t x, int16_t y, bool zonePower);
    void setSmoke(int16_t x, int16_t y, bool zonePower);
    void incRateOfGrowth(int16_t x, int16_t y, int16_t amount);
    void doRoad(int16_t x, int16_t y);
    void doRail(int16_t x, int16_t y);
    void doTraffic();
    bool findPerimeterRoad(int16_t& x, int16_t& y) const;
    bool tryDrive(int16_t startX, int16_t startY, ZoneType source,
                  int16_t* stackX, int16_t* stackY, int& stackLen);
    bool tryGo(int16_t& curX, int16_t& curY, int& lastDir);
    bool driveDone(int16_t x, int16_t y, ZoneType source) const;
    void addToTrafficDensityMap(const int16_t* stackX, const int16_t* stackY, int stackLen);
    void collectTax();
    void computeTaxAndFunds();
    void doBudgetNow(bool fromMenu);
    void updateFundEffects();
    void evalCity();
    void updateValves();
    void smoothOverlay(uint8_t mem[SUB_Y + 1][SUB_X + 1]);

    // Dynamic Sprite Pool (fixed-size, zero heap allocation)
    SimSprite sprites[MAX_SPRITES];
    int16_t   spriteCycle;
    bool      hasOpenBridge;

    // Sprite Submodule Helpers (src/sprite.cpp)
    SimSprite* makeSprite(SpriteType type, int16_t x, int16_t y);
    void initSprite(SimSprite& s, SpriteType type, int16_t x, int16_t y);
    int16_t getSpriteChar(int16_t px, int16_t py) const;
    bool spriteNotInBounds(const SimSprite& s) const;
    bool checkSpriteCollision(const SimSprite& s1, const SimSprite& s2) const;
    void explodeSprite(SimSprite& s);
    void destroyMapTile(int16_t px, int16_t py);
    void startFire(int16_t tileX, int16_t tileY);
    bool tryOpenBridge(const SimSprite& s);
    void doTrainSprite(SimSprite& s);
    void doCopterSprite(SimSprite& s);
    void doAirplaneSprite(SimSprite& s);
    void doShipSprite(SimSprite& s);
    void doMonsterSprite(SimSprite& s);
    void doTornadoSprite(SimSprite& s);
    void doExplosionSprite(SimSprite& s);
    void doBusSprite(SimSprite& s);

    // Single-Step Undo Backup (snapshots map and funds before each tool action)
    uint16_t undoMap[WORLD_Y][WORLD_X];              // 120 x 100 x 2 = 24,000 bytes
    int32_t  undoFunds;
    bool     undoAvailable;

    // Helpers for zone building and tool mechanics
    void backupUndoState();
    int32_t getEffectiveToolCost(SimTool tool, int16_t x, int16_t y) const;
    bool checkZoneBounds(int16_t x, int16_t y, int16_t w, int16_t h) const;
    void placeZone(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t baseTile);
    void bulldozeTile(int16_t x, int16_t y);
    void connectRoads(int16_t x, int16_t y);
    void connectWires(int16_t x, int16_t y);
    void connectRails(int16_t x, int16_t y);
    void fixTileConnections(int16_t x, int16_t y);
    void fixAdjacentConnections(int16_t x, int16_t y);
    void connectZonePerimeterWires(int16_t x, int16_t y, int16_t w, int16_t h);
    void setCoalSmoke(int16_t x, int16_t y);
    bool checkRoadConnection(int16_t x, int16_t y) const;
};
