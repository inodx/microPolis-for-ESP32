#include "micropolis_engine.h"

#ifdef ARDUINO
#include <Arduino.h>
#endif

// =============================================================================
// Micropolis Advisor & Event Messaging Subsystem
// Ported from canonical MicropolisCore message.cpp / s_msg.c
// =============================================================================

const char* MicropolisEngine::getMessageText(MessageNumber mesgNum) {
    static const char* const kMessageTexts[MESSAGE_LAST + 1] = {
        "",                                               // 0:  MESSAGE_NONE
        "More residential zones needed.",                 // 1:  MESSAGE_NEED_MORE_RESIDENTIAL
        "More commercial zones needed.",                  // 2:  MESSAGE_NEED_MORE_COMMERCIAL
        "More industrial zones needed.",                  // 3:  MESSAGE_NEED_MORE_INDUSTRIAL
        "More roads required.",                           // 4:  MESSAGE_NEED_MORE_ROADS
        "Inadequate rail system.",                        // 5:  MESSAGE_NEED_MORE_RAILS
        "Build a Power Plant.",                           // 6:  MESSAGE_NEED_ELECTRICITY
        "Residents demand a Stadium.",                    // 7:  MESSAGE_NEED_STADIUM
        "Industry requires a Sea Port.",                  // 8:  MESSAGE_NEED_SEAPORT
        "Commerce requires an Airport.",                  // 9:  MESSAGE_NEED_AIRPORT
        "Pollution very high.",                           // 10: MESSAGE_HIGH_POLLUTION
        "Crime very high.",                               // 11: MESSAGE_HIGH_CRIME
        "Frequent traffic jams reported.",                // 12: MESSAGE_TRAFFIC_JAMS
        "Citizens demand a Fire Department.",             // 13: MESSAGE_NEED_FIRE_STATION
        "Citizens demand a Police Department.",           // 14: MESSAGE_NEED_POLICE_STATION
        "Blackouts reported. Check power map.",           // 15: MESSAGE_BLACKOUTS_REPORTED
        "Citizens upset. The tax rate is too high.",      // 16: MESSAGE_TAX_TOO_HIGH
        "Roads deteriorating, due to lack of funds.",     // 17: MESSAGE_ROAD_NEEDS_FUNDING
        "Fire departments need funding.",                 // 18: MESSAGE_FIRE_STATION_NEEDS_FUNDING
        "Police departments need funding.",               // 19: MESSAGE_POLICE_NEEDS_FUNDING
        "Fire reported !",                                // 20: MESSAGE_FIRE_REPORTED
        "A Monster has been sighted !!",                  // 21: MESSAGE_MONSTER_SIGHTED
        "Tornado reported !!",                            // 22: MESSAGE_TORNADO_SIGHTED
        "Major earthquake reported !!!",                  // 23: MESSAGE_EARTHQUAKE
        "A plane has crashed !",                          // 24: MESSAGE_PLANE_CRASHED
        "Shipwreck reported !",                           // 25: MESSAGE_SHIP_CRASHED
        "A train crashed !",                              // 26: MESSAGE_TRAIN_CRASHED
        "A helicopter crashed !",                         // 27: MESSAGE_HELICOPTER_CRASHED
        "Unemployment rate is high.",                     // 28: MESSAGE_HIGH_UNEMPLOYMENT
        "YOUR CITY HAS GONE BROKE!",                      // 29: MESSAGE_NO_MONEY
        "Firebombing reported !",                         // 30: MESSAGE_FIREBOMBING
        "Need more parks.",                               // 31: MESSAGE_NEED_MORE_PARKS
        "Explosion detected !",                           // 32: MESSAGE_EXPLOSION_REPORTED
        "Insufficient funds to build that.",              // 33: MESSAGE_NOT_ENOUGH_FUNDS
        "Area must be bulldozed first.",                  // 34: MESSAGE_BULLDOZE_AREA_FIRST
        "Population has reached 2,000.",                  // 35: MESSAGE_REACHED_TOWN
        "Population has reached 10,000.",                 // 36: MESSAGE_REACHED_CITY
        "Population has reached 50,000.",                 // 37: MESSAGE_REACHED_CAPITAL
        "Population has reached 100,000.",                // 38: MESSAGE_REACHED_METROPOLIS
        "Population has reached 500,000.",                // 39: MESSAGE_REACHED_MEGALOPOLIS
        "Brownouts, build another Power Plant.",          // 40: MESSAGE_NOT_ENOUGH_POWER
        "Heavy Traffic reported.",                        // 41: MESSAGE_HEAVY_TRAFFIC
        "Flooding reported !!",                           // 42: MESSAGE_FLOODING_REPORTED
        "A Nuclear Meltdown has occurred !!!",            // 43: MESSAGE_NUCLEAR_MELTDOWN
        "They're rioting in the streets !!",              // 44: MESSAGE_RIOTS_REPORTED
        "Started a New City.",                            // 45: MESSAGE_STARTED_NEW_CITY
        "Restored a Saved City.",                         // 46: MESSAGE_LOADED_SAVED_CITY
        "You won the scenario!",                          // 47: MESSAGE_SCENARIO_WON
        "You lost the scenario!"                          // 48: MESSAGE_SCENARIO_LOST
    };

    int idx = (int)mesgNum;
    if (idx < 0 || idx > MESSAGE_LAST) {
        return "";
    }
    return kMessageTexts[idx];
}

void MicropolisEngine::sendMessage(MessageNumber mesgNum, int16_t x, int16_t y,
                                   bool picture, bool important) {
    if (mesgNum <= MESSAGE_NONE || mesgNum > MESSAGE_LAST) {
        return;
    }

    if (messageCallback) {
        messageCallback(mesgNum, x, y, picture, important);
        return;
    }

#ifdef ARDUINO
    static const char* const kMonths[12] = {
        "Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec"
    };
    const char* text = getMessageText(mesgNum);
    if (x >= 0 && y >= 0) {
        Serial.printf("[MSG %u %s] (#%d)%s %s @(%d,%d)\n",
                      (unsigned)stats.year,
                      kMonths[stats.month % 12],
                      (int)mesgNum,
                      important ? " [!]" : "",
                      text,
                      (int)x, (int)y);
    } else {
        Serial.printf("[MSG %u %s] (#%d)%s %s\n",
                      (unsigned)stats.year,
                      kMonths[stats.month % 12],
                      (int)mesgNum,
                      important ? " [!]" : "",
                      text);
    }
#endif
}

void MicropolisEngine::checkGrowth() {
    int32_t msgTick = stats.cityTime >> 4;
    if ((msgTick & 3) != 0) {
        return;
    }

    int32_t thisCityPop = (stats.resPop + stats.comPop * 8 + stats.indPop * 8) * 20;

    if (cityPopLast > 0) {
        int16_t category = 0;
        if (thisCityPop >= 500000)      category = 5; // Megalopolis
        else if (thisCityPop >= 100000) category = 4; // Metropolis
        else if (thisCityPop >= 50000)  category = 3; // Capital
        else if (thisCityPop >= 10000)  category = 2; // City
        else if (thisCityPop >= 2000)   category = 1; // Town

        if (category > 0 && category > categoryLast) {
            MessageNumber milestone = MESSAGE_NONE;
            switch (category) {
                case 1: milestone = MESSAGE_REACHED_TOWN; break;
                case 2: milestone = MESSAGE_REACHED_CITY; break;
                case 3: milestone = MESSAGE_REACHED_CAPITAL; break;
                case 4: milestone = MESSAGE_REACHED_METROPOLIS; break;
                case 5: milestone = MESSAGE_REACHED_MEGALOPOLIS; break;
                default: break;
            }
            if (milestone != MESSAGE_NONE) {
                sendMessage(milestone, -1, -1, true, true);
            }
            categoryLast = category;
        }
    }

    cityPopLast = thisCityPop;
}

void MicropolisEngine::sendMessages() {
    checkGrowth();

    int32_t totalZonePop = (int32_t)resZonePop + (int32_t)comZonePop + (int32_t)indZonePop;
    int32_t powerPop = (int32_t)stats.powerPlantsCoal + (int32_t)stats.powerPlantsNuclear;
    int32_t msgTick = stats.cityTime >> 4;

    switch (msgTick & 63) {
        case 1:
            if ((totalZonePop / 4) >= resZonePop) {
                sendMessage(MESSAGE_NEED_MORE_RESIDENTIAL);
            }
            break;

        case 5:
            if ((totalZonePop / 8) >= comZonePop) {
                sendMessage(MESSAGE_NEED_MORE_COMMERCIAL);
            }
            break;

        case 10:
            if ((totalZonePop / 8) >= indZonePop) {
                sendMessage(MESSAGE_NEED_MORE_INDUSTRIAL);
            }
            break;

        case 14:
            if (totalZonePop > 10 && (totalZonePop * 2) > roadTotal) {
                sendMessage(MESSAGE_NEED_MORE_ROADS);
            }
            break;

        case 18:
            if (totalZonePop > 50 && totalZonePop > railTotal) {
                sendMessage(MESSAGE_NEED_MORE_RAILS);
            }
            break;

        case 22:
            if (totalZonePop > 10 && powerPop == 0) {
                sendMessage(MESSAGE_NEED_ELECTRICITY);
            }
            break;

        case 26:
            if (stats.resPop > 500 && stadiumPop == 0) {
                sendMessage(MESSAGE_NEED_STADIUM);
            }
            break;

        case 28:
            if (stats.indPop > 70 && seaportPop == 0) {
                sendMessage(MESSAGE_NEED_SEAPORT);
            }
            break;

        case 30:
            if (stats.comPop > 100 && airportPop == 0) {
                sendMessage(MESSAGE_NEED_AIRPORT);
            }
            break;

        case 32: {
            int32_t tm = (int32_t)unpoweredZoneCount + (int32_t)poweredZoneCount;
            if (tm > 0) {
                if (((float)poweredZoneCount / (float)tm) < 0.7f) {
                    sendMessage(MESSAGE_BLACKOUTS_REPORTED);
                }
            }
            break;
        }

        case 35:
            if (pollutionAverage > 60) {
                sendMessage(MESSAGE_HIGH_POLLUTION, pollutionMaxX, pollutionMaxY, true);
            }
            break;

        case 42:
            if (crimeAverage > 100) {
                sendMessage(MESSAGE_HIGH_CRIME, crimeMaxX, crimeMaxY, true);
            }
            break;

        case 45:
            if (stats.totalPop > 60 && stats.trafficAverage > 180) {
                sendMessage(MESSAGE_TRAFFIC_JAMS);
            }
            break;

        case 48:
            if (fireStationPop == 0 && stats.totalPop > 20) {
                sendMessage(MESSAGE_NEED_FIRE_STATION);
            }
            break;

        case 51:
            if (policeStationPop == 0 && stats.totalPop > 20) {
                sendMessage(MESSAGE_NEED_POLICE_STATION);
            }
            break;

        case 54:
            if (stats.cityTax > 12) {
                sendMessage(MESSAGE_TAX_TOO_HIGH);
            }
            break;

        case 57:
            if (roadEffect < 24 && roadTotal > 30) {
                sendMessage(MESSAGE_ROAD_NEEDS_FUNDING);
            }
            break;

        case 60:
            if (fireEffect < 700 && stats.totalPop > 20) {
                sendMessage(MESSAGE_FIRE_STATION_NEEDS_FUNDING);
            }
            break;

        case 63:
            if (policeEffect < 700 && stats.totalPop > 20) {
                sendMessage(MESSAGE_POLICE_NEEDS_FUNDING);
            }
            break;

        default:
            break;
    }
}
