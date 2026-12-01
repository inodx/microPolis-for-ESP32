#include "micropolis_engine.h"
#include <stdlib.h>

#ifdef ARDUINO
#include <Arduino.h>
#endif
// -----------------------------------------------------------------------------
// Save & Load (Original Micropolis / SimCity Classic .cty 27,120-byte format)
// Layout (all 16-bit Big-Endian, 32-bit values packed as high16/low16 in miscHis):
//   0x0000: resHis[240]        (480 B)
//   0x01E0: comHis[240]        (480 B)
//   0x03C0: indHis[240]        (480 B)
//   0x05A0: crimeHis[240]      (480 B)
//   0x0780: pollutionHis[240]  (480 B)
//   0x0960: moneyHis[240]      (480 B)
//   0x0B40: miscHis[120]       (240 B)
//   0x0C30: map[120][100]      (24,000 B, column-major x=0..119, y=0..99)
// Load also accepts 27,248-byte MacBinary .cty (128B header + 27,120B payload).
// -----------------------------------------------------------------------------
static inline void putBE16(uint8_t* dst, uint16_t v) {
    dst[0] = (uint8_t)((v >> 8) & 0xFF);
    dst[1] = (uint8_t)(v & 0xFF);
}

static inline uint16_t getBE16(const uint8_t* src) {
    return (uint16_t)(((uint16_t)src[0] << 8) | (uint16_t)src[1]);
}

static inline void setMiscBE32(int16_t* misc, int idx, int32_t v) {
    uint32_t u = (uint32_t)v;
    misc[idx]     = (int16_t)(uint16_t)((u >> 16) & 0xFFFF);
    misc[idx + 1] = (int16_t)(uint16_t)(u & 0xFFFF);
}

static inline int32_t getMiscBE32(const int16_t* misc, int idx) {
    uint32_t hi = (uint16_t)misc[idx];
    uint32_t lo = (uint16_t)misc[idx + 1];
    return (int32_t)((hi << 16) | lo);
}

static inline int16_t clampToInt16(int32_t v) {
    if (v > 32767) return 32767;
    if (v < -32768) return -32768;
    return (int16_t)v;
}

static inline int16_t clampRange16(int32_t v, int16_t lo, int16_t hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return (int16_t)v;
}

static bool writeBE16Array(fs::File& file, const uint16_t* src, size_t count) {
    uint8_t buf[HISTORY_LEN * 2];
    size_t offset = 0;
    while (offset < count) {
        size_t chunk = count - offset;
        if (chunk > HISTORY_LEN) chunk = HISTORY_LEN;
        for (size_t i = 0; i < chunk; i++) {
            putBE16(&buf[i * 2], src[offset + i]);
        }
        if (file.write(buf, chunk * 2) != chunk * 2) return false;
        offset += chunk;
    }
    return true;
}

static bool readBE16Array(fs::File& file, uint16_t* dst, size_t count) {
    uint8_t buf[HISTORY_LEN * 2];
    size_t offset = 0;
    while (offset < count) {
        size_t chunk = count - offset;
        if (chunk > HISTORY_LEN) chunk = HISTORY_LEN;
        if (file.read(buf, chunk * 2) != chunk * 2) return false;
        for (size_t i = 0; i < chunk; i++) {
            dst[offset + i] = getBE16(&buf[i * 2]);
        }
        offset += chunk;
    }
    return true;
}

static int16_t computeOverlayAverage(const uint8_t mem[SUB_Y + 1][SUB_X + 1]) {
    uint32_t sum = 0;
    const uint32_t total = (uint32_t)(SUB_Y + 1) * (uint32_t)(SUB_X + 1);
    for (int y = 0; y <= SUB_Y; y++) {
        for (int x = 0; x <= SUB_X; x++) {
            sum += mem[y][x];
        }
    }
    return (int16_t)(sum / total);
}

bool MicropolisEngine::saveCity(fs::FS& fs, const char* path) {
    fs::File file = fs.open(path, FILE_WRITE);
    if (!file) return false;

    // Pack current engine state into canonical Micropolis miscHis[120]
    // while preserving any extra original fields loaded from a .cty file.
    if (miscHis[1] == 0) miscHis[1] = 4; // externalMarket default
    miscHis[2]  = clampToInt16(stats.resPop);
    miscHis[3]  = clampToInt16(stats.comPop);
    miscHis[4]  = clampToInt16(stats.indPop);
    miscHis[5]  = stats.resValve;
    miscHis[6]  = stats.comValve;
    miscHis[7]  = stats.indValve;

    int32_t yearsElapsed = (stats.year >= 1900) ? (int32_t)(stats.year - 1900) : 0;
    int32_t ctyCityTime  = yearsElapsed * 48 + (int32_t)(stats.month % 12) * 4 + (int32_t)((stats.cityTime & 15) / 4);
    setMiscBE32(miscHis, 8, ctyCityTime);

    miscHis[12] = computeOverlayAverage(landValueMem);
    miscHis[13] = crimeAverage;
    miscHis[14] = pollutionAverage;
    miscHis[16] = stats.cityClass;
    miscHis[17] = stats.cityScore;

    setMiscBE32(miscHis, 50, stats.totalFunds);
    miscHis[56] = stats.cityTax;
    miscHis[57] = simSpeed;

    int32_t policeFixed = ((int32_t)stats.policePercent * 65536 + 50) / 100;
    int32_t fireFixed   = ((int32_t)stats.firePercent   * 65536 + 50) / 100;
    int32_t roadFixed   = ((int32_t)stats.roadPercent   * 65536 + 50) / 100;
    setMiscBE32(miscHis, 58, policeFixed);
    setMiscBE32(miscHis, 60, fireFixed);
    setMiscBE32(miscHis, 62, roadFixed);

    // 1. Write 6 history arrays (6 x 480 = 2,880 bytes, Big-Endian)
    bool ok = writeBE16Array(file, resHis, HISTORY_LEN) &&
              writeBE16Array(file, comHis, HISTORY_LEN) &&
              writeBE16Array(file, indHis, HISTORY_LEN) &&
              writeBE16Array(file, crimeHis, HISTORY_LEN) &&
              writeBE16Array(file, pollutionHis, HISTORY_LEN) &&
              writeBE16Array(file, moneyHis, HISTORY_LEN);

    // 2. Write miscHis[120] (240 bytes, Big-Endian)
    if (ok) {
        uint8_t miscBuf[MISC_HISTORY_LEN * 2];
        for (int i = 0; i < MISC_HISTORY_LEN; i++) {
            putBE16(&miscBuf[i * 2], (uint16_t)miscHis[i]);
        }
        ok = (file.write(miscBuf, sizeof(miscBuf)) == sizeof(miscBuf));
    }

    // 3. Write map in canonical column-major order: x = 0..119, y = 0..99 (24,000 bytes, Big-Endian)
    if (ok) {
        uint8_t colBuf[WORLD_Y * 2];
        for (int x = 0; x < WORLD_X; x++) {
            for (int y = 0; y < WORLD_Y; y++) {
                putBE16(&colBuf[y * 2], map[y][x]);
            }
            if (file.write(colBuf, sizeof(colBuf)) != sizeof(colBuf)) {
                ok = false;
                break;
            }
        }
    }

    file.close();
    return ok;
}

bool MicropolisEngine::loadCity(fs::FS& fs, const char* path) {
    fs::File file = fs.open(path, FILE_READ);
    if (!file || file.isDirectory()) {
        if (file) file.close();
        return false;
    }

    size_t fileSize = file.size();

    // Canonical Micropolis .cty (27,120 B) or MacBinary-wrapped .cty (128 + 27,120 = 27,248 B)
    size_t dataOffset = 0;
    if (fileSize == CTY_FILE_SIZE) {
        dataOffset = 0;
    } else if (fileSize == CTY_FILE_SIZE + CTY_MACBINARY_HEADER_SIZE) {
        dataOffset = CTY_MACBINARY_HEADER_SIZE;
    } else {
        file.close();
        return false;
    }

    if (dataOffset > 0 && !file.seek(dataOffset)) {
        file.close();
        return false;
    }

    // 1. Read 6 history arrays (Big-Endian)
    if (!readBE16Array(file, resHis, HISTORY_LEN) ||
        !readBE16Array(file, comHis, HISTORY_LEN) ||
        !readBE16Array(file, indHis, HISTORY_LEN) ||
        !readBE16Array(file, crimeHis, HISTORY_LEN) ||
        !readBE16Array(file, pollutionHis, HISTORY_LEN) ||
        !readBE16Array(file, moneyHis, HISTORY_LEN)) {
        file.close();
        return false;
    }

    // 2. Read miscHis[120] (Big-Endian)
    uint8_t miscBuf[MISC_HISTORY_LEN * 2];
    if (file.read(miscBuf, sizeof(miscBuf)) != sizeof(miscBuf)) {
        file.close();
        return false;
    }
    for (int i = 0; i < MISC_HISTORY_LEN; i++) {
        miscHis[i] = (int16_t)getBE16(&miscBuf[i * 2]);
    }

    // 3. Read map in column-major order: x = 0..119, y = 0..99 (Big-Endian)
    uint8_t colBuf[WORLD_Y * 2];
    for (int x = 0; x < WORLD_X; x++) {
        if (file.read(colBuf, sizeof(colBuf)) != sizeof(colBuf)) {
            file.close();
            return false;
        }
        for (int y = 0; y < WORLD_Y; y++) {
            map[y][x] = getBE16(&colBuf[y * 2]);
        }
    }

    file.close();

    // 4. Restore all supported values from miscHis into engine state
    stats.resPop = (miscHis[2] > 0) ? (int32_t)miscHis[2] : 0;
    stats.comPop = (miscHis[3] > 0) ? (int32_t)miscHis[3] : 0;
    stats.indPop = (miscHis[4] > 0) ? (int32_t)miscHis[4] : 0;

    stats.resValve = clampRange16(miscHis[5], -2000, 2000);
    stats.comValve = clampRange16(miscHis[6], -1500, 1500);
    stats.indValve = clampRange16(miscHis[7], -1500, 1500);

    int32_t ctyCityTime = getMiscBE32(miscHis, 8);
    if (ctyCityTime < 0) ctyCityTime = 0;
    stats.year     = (uint16_t)(1900 + (ctyCityTime / 48));
    stats.month    = (uint8_t)((ctyCityTime % 48) / 4);
    stats.cityTime = ctyCityTime * 4;

    stats.cityClass = clampRange16(miscHis[16], 0, 5);
    stats.cityScore = clampRange16(miscHis[17], 0, 1000);

    stats.totalFunds = getMiscBE32(miscHis, 50);

    int16_t tax = miscHis[56];
    stats.cityTax = (tax >= 0 && tax <= 20) ? tax : 7;

    int16_t spd = miscHis[57];
    simSpeed = (spd >= 0 && spd <= 3) ? spd : 2;

    int32_t policeFixed = getMiscBE32(miscHis, 58);
    int32_t fireFixed   = getMiscBE32(miscHis, 60);
    int32_t roadFixed   = getMiscBE32(miscHis, 62);
    stats.policePercent = clampRange16((int32_t)(((int64_t)policeFixed * 100 + 32768) / 65536), 0, 100);
    stats.firePercent   = clampRange16((int32_t)(((int64_t)fireFixed   * 100 + 32768) / 65536), 0, 100);
    stats.roadPercent   = clampRange16((int32_t)(((int64_t)roadFixed   * 100 + 32768) / 65536), 0, 100);

    // 5. Rebuild overlays and derived state from loaded map & miscHis
    clearSprites();
    clearUndo();
    stepPhase = 0;
    stats.trafficAverage = 0;
    stats.powerShortage = false;
    memset(trafficDensityMap, 0, sizeof(trafficDensityMap));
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
    roadTotal = 0;
    railTotal = 0;
    fireStationPop = 0;
    policeStationPop = 0;
    firePop = 0;
    scanFirePop = 0;
    roadEffect   = (int16_t)((stats.roadPercent * 32) / 100);
    fireEffect   = (int16_t)(stats.firePercent * 10);
    policeEffect = (int16_t)(stats.policePercent * 10);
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

    uint8_t initLV  = (miscHis[12] > 0) ? (uint8_t)clampRange16(miscHis[12], 0, 255) : 128;
    uint8_t initCr  = (miscHis[13] > 0) ? (uint8_t)clampRange16(miscHis[13], 0, 255) : 0;
    uint8_t initPol = (miscHis[14] > 0) ? (uint8_t)clampRange16(miscHis[14], 0, 255) : 0;
    memset(landValueMem, initLV, sizeof(landValueMem));
    memset(crimeRateMap, 0, sizeof(crimeRateMap));
    memset(pollutionDensityMap, 0, sizeof(pollutionDensityMap));
    pollutionAverage = initPol;
    pollutionMaxX = -1;
    pollutionMaxY = -1;
    crimeAverage = initCr;
    crimeMaxX = -1;
    crimeMaxY = -1;

    int32_t resPopCount = 0, comPopCount = 0, indPopCount = 0;
    for (int y = 0; y < WORLD_Y; y++) {
        for (int x = 0; x < WORLD_X; x++) {
            uint16_t raw = map[y][x];
            uint16_t tid = raw & TILE_MASK;
            if (tid >=FOUNTAIN && tid<=TELELAST)
                map[y][x]|= ANIMBIT ;

            if (raw & ZONEBIT) {
                if (isResidential(raw)) {
                    if (tid == HOSPITAL || (tid >= HOSPITALBASE && tid < CHURCHBASE)) {
                        hospitalPop++;
                    } else if (tid == CHURCH || (tid >= CHURCHBASE && tid <= LASTRES)) {
                        churchPop++;
                    } else {
                        resZonePop++;
                        resPopCount += (tid == FREEZ) ? doFreePop(x, y) : getResZonePop(tid);
                    }
                }
                else if (isCommercial(raw)) {
                    comZonePop++;
                    comPopCount += (tid == COMCLR) ? 0 : getComZonePop(tid);
                }
                else if (isIndustrial(raw)) {
                    indZonePop++;
                    indPopCount += (tid == INDCLR) ? 0 : getIndZonePop(tid);
                }
                else if (tid == STADIUM || tid == FULLSTADIUM) stadiumPop++;
                else if (tid == PORT || tid == PORTBASE) seaportPop++;
                else if (tid == AIRPORT || tid == AIRPORTBASE) airportPop++;
                else if (tid == FIRESTATION || tid == FIRESTBASE) {
                    fireStationPop++;
                }
                else if (tid == POLICESTATION || tid == POLICESTBASE) {
                    policeStationPop++;
                }
                else {
                    if (tid >=COALBASE && tid <=LASTPOWERPLANT) break;
                    if (tid >=NUCLEARBASE && tid <=LASTZONE) break;
                    map[y][x]&= ~ZONEBIT;
                }
            }
        }
    }

    if (stats.resPop == 0 && stats.comPop == 0 && stats.indPop == 0) {
        stats.resPop = resPopCount;
        stats.comPop = comPopCount;
        stats.indPop = indPopCount;
    }
    int32_t targetService = stats.resPop >> 8;
    if (hospitalPop < targetService)      needHospital = 1;
    else if (hospitalPop > targetService) needHospital = -1;
    if (churchPop < targetService)        needChurch = 1;
    else if (churchPop > targetService)   needChurch = -1;

    stats.totalPop = (stats.resPop + stats.comPop * 8 + stats.indPop * 8) * 20;

    doPollutionScan();
    updatePopDensity();
    updateLandValueAndComRate();
    doPowerScan();
    doCrimeScan();
    doFireScan();

    if (stats.resValve == 0 && stats.comValve == 0 && stats.indValve == 0) {
        updateValves();
    }
    if (miscHis[17] <= 0) {
        evalCity();
    }

    return true;
}
