#pragma once

#include <stdint.h>
#include <stdbool.h>

// =============================================================================
// Micropolis (SimCity Classic) ESP32 Port
// Global Constants, Tile Definitions, and Data Structures
// Compatible with Micropolis / SimCity Classic `MapTileCharacters`
// =============================================================================

#define WORLD_X 120
#define WORLD_Y 100

// Half-resolution grid dimensions (2x2 tile blocks for traffic density map)
#define WORLD_X_2 (WORLD_X / 2) // 60
#define WORLD_Y_2 (WORLD_Y / 2) // 50

// Subgrid dimensions (8x8 tile macro blocks)
#define SUB_X (WORLD_X / 8) // 15
#define SUB_Y (WORLD_Y / 8) // 12 (rounded up / 13)

#define HISTORY_LEN 240
#define MISC_HISTORY_LEN 120
#define CTY_FILE_SIZE 27120
#define CTY_MACBINARY_HEADER_SIZE 128

// -----------------------------------------------------------------------------
// Tile Bit Masks (Micropolis 16-bit packed tile format)
// Bits 0-9: Graphic Tile Index (0..1023)
// Bits 10-15: Simulation & Status Flags
// -----------------------------------------------------------------------------
#define LOMASK      0x03FF  // Mask for graphic tile index
#define TILE_MASK   0x03FF  // Same as LOMASK
#define ANIMBIT     0x0400  // Animated tile flag (radar, smoke, fire)
#define BULLBIT     0x0800  // Bulldozable flag
#define ZONEBIT     0x1000  // Center of a zone / structural building
#define BURNBIT     0x2000  // Flammable tile (can catch fire)
#define CONDBIT     0x4000  // Conductive tile (transmits electricity)
#define PWRBIT      0x8000  // Powered tile (currently energized)

#define ALLBITS     (ANIMBIT | BULLBIT | ZONEBIT | BURNBIT | CONDBIT | PWRBIT)

// -----------------------------------------------------------------------------
// MapTileCharacters Enum (Complete canonical Micropolis / SimCity Classic tile set)
// Matches official `tiles.png` (960+ tiles of 16x16 pixels)
// -----------------------------------------------------------------------------
enum MapTileCharacters : uint16_t {
    // Terrain: Dirt, Clear land & Water
    DIRT            = 0,
    DIRT_1          = 1,
    RIVER           = 2,    // Open water
    REDGE           = 3,    // River edge / coastline
    CHANNEL         = 4,    // Water channel / shipping lane
    RIVER_EDGE_0    = 5,
    RIVER_EDGE_1    = 6,
    RIVER_EDGE_2    = 7,
    RIVER_EDGE_3    = 8,
    RIVER_EDGE_4    = 9,
    RIVER_EDGE_5    = 10,
    RIVER_EDGE_6    = 11,
    RIVER_EDGE_7    = 12,
    RIVER_EDGE_8    = 13,
    RIVER_EDGE_9    = 14,
    RIVER_EDGE_10   = 15,
    RIVER_EDGE_11   = 16,
    RIVER_EDGE_12   = 17,
    RIVER_EDGE_13   = 18,
    RIVER_EDGE_14   = 19,
    RIVER_EDGE_15   = 20,

    // Nature: Woods, Forest & Park tiles (21..43)
    FIRSTRBN        = 21,
    TREEBASE        = 21,
    WOODS_LOW       = 21,
    WOODS_2         = 22,
    WOODS_3         = 23,
    WOODS_4         = 24,
    WOODS_5         = 25,
    WOODS_6         = 26,
    WOODS_7         = 27,
    WOODS_8         = 28,
    WOODS_9         = 29,
    WOODS_10        = 30,
    WOODS_11        = 31,
    WOODS_12        = 32,
    WOODS_13        = 33,
    WOODS_14        = 34,
    WOODS_15        = 35,
    LASTTREE        = 36,
    WOODS           = 37,   // Dense woods
    UNUSED_TRASH1   = 38,
    UNUSED_TRASH2   = 39,
    WOODS_HIGH      = 39,
    WOODS2          = 40,   // Park tiles (40..43)
    WOODS3          = 41,
    WOODS4          = 42,
    WOODS5          = 43,
    WOODS_END       = 43,
    PARKBASE        = 40,   // Park tiles base (WOODS2..WOODS5)
    PARK_1          = 40,
    PARK_2          = 41,
    PARK_3          = 42,
    PARK_4          = 43,
    LASTPARK        = 43,

    // Disasters & Ruins: Rubble, Flood, Radiation, Fire (44..63)
    RUBBLEBASE      = 44,
    RUBBLE          = 44,   // 44..47: 4 Rubble decay variants
    RUBBLE1         = 44,
    RUBBLE2         = 45,
    RUBBLE3         = 46,
    RUBBLE4         = 47,
    LASTRUBBLE      = 47,

    FLOOD           = 48,   // 48..51: Flood water tiles
    FLOOD1          = 48,
    FLOOD2          = 49,
    FLOOD3          = 50,
    LASTFLOOD       = 51,

    RADTILE         = 52,   // 52..55: Radioactive contamination
    RADTILE1        = 52,
    RADTILE2        = 53,
    RADTILE3        = 54,
    LASTRAD         = 55,

    FIREBASE        = 56,   // 56..63: Animated Fire flames
    FIRE            = 56,
    FIRE1           = 56,
    FIRE2           = 57,
    FIRE3           = 58,
    FIRE4           = 59,
    FIRE5           = 60,
    FIRE6           = 61,
    FIRE7           = 62,
    LASTFIRE        = 63,

    // Transportation: Roads & Traffic (64..206)
    // Canonical Micropolis MapTileCharacters matching official tiles.png
    ROADBASE        = 64,   // Base road tile (= HBRIDGE)
    HBRIDGE         = 64,   // Horizontal road bridge over water (E-W)
    ROAD_BRIDGE_H   = 64,   // Alias for HBRIDGE
    VBRIDGE         = 65,   // Vertical road bridge over water (N-S)
    ROAD_BRIDGE_V   = 65,   // Alias for VBRIDGE
    ROADS           = 66,   // Horizontal road (E-W)
    ROADH           = 66,   // Alias for ROADS
    ROADS2          = 67,   // Vertical road (N-S)
    ROADV           = 67,   // Alias for ROADS2
    ROADS3          = 68,   // Corner North-East
    ROAD_CORNER_NE  = 68,
    ROADS4          = 69,   // Corner South-East
    ROAD_CORNER_SE  = 69,
    ROADS5          = 70,   // Corner South-West
    ROAD_CORNER_SW  = 70,
    ROADS6          = 71,   // Corner North-West
    ROAD_CORNER_NW  = 71,
    ROADS7          = 72,   // T-junction North (W+N+E)
    ROAD_T_NORTH    = 72,
    ROADS8          = 73,   // T-junction East (N+E+S)
    ROAD_T_EAST     = 73,
    ROADS9          = 74,   // T-junction South (E+S+W)
    ROAD_T_SOUTH    = 74,
    ROADS10         = 75,   // T-junction West (S+W+N)
    ROAD_T_WEST     = 75,
    INTERSECTION    = 76,   // 4-way crossroad
    ROAD_INTERSECT  = 76,
    ROAD_CROSS      = 76,
    HROADPOWER      = 77,   // Horizontal road crossing vertical powerline
    VROADPOWER      = 78,   // Vertical road crossing horizontal powerline
    BRWH            = 79,   // Horizontal bridge water

    // Low Traffic Roads (80..95: traffic variants of roads)
    LTRFBASE        = 80,
    LASTLTRF        = 95,
    BRWV            = 95,   // Vertical bridge water

    // High Traffic Roads (144..159: heavy traffic variants of roads)
    HTRFBASE        = 144,
    LASTHTRF        = 159,
    LASTROAD        = 206,

    // Utilities: Power Lines (208..222)
    POWERBASE       = 208,
    HPOWER          = 208,  // Horizontal wire over water (E-W)
    VPOWER          = 209,  // Vertical wire over water (N-S)
    LHPOWER         = 210,  // Horizontal wire on land (E-W)
    WIRE_STUB       = 210,  // Alias for LHPOWER
    WIRE_H          = 210,
    LVPOWER         = 211,  // Vertical wire on land (N-S)
    WIRE_V          = 211,
    LVPOWER2        = 212,  // Corner North-East
    WIRE_CORNER_NE  = 212,
    LVPOWER3        = 213,  // Corner South-East
    WIRE_CORNER_SE  = 213,
    LVPOWER4        = 214,  // Corner South-West
    WIRE_CORNER_SW  = 214,
    LVPOWER5        = 215,  // Corner North-West
    WIRE_CORNER_NW  = 215,
    LVPOWER6        = 216,  // T-junction North
    WIRE_T_NORTH    = 216,
    LVPOWER7        = 217,  // T-junction East
    WIRE_T_EAST     = 217,
    LVPOWER8        = 218,  // T-junction South
    WIRE_T_SOUTH    = 218,
    LVPOWER9        = 219,  // T-junction West
    WIRE_T_WEST     = 219,
    LVPOWER10       = 220,  // 4-way wire crossing
    WIRE_CROSS      = 220,
    RAILHPOWERV     = 221,  // Horizontal rail crossing vertical powerline
    RAILVPOWERH     = 222,  // Vertical rail crossing horizontal powerline
    LASTPOWER       = 222,

    // Transportation: Railroads (224..238)
    RAILBASE        = 224,
    HRAIL           = 224,  // Horizontal rail bridge over water (E-W)
    HRAILWATER      = 224,  // Alias for HRAIL
    VRAIL           = 225,  // Vertical rail bridge over water (N-S)
    VRAILWATER      = 225,  // Alias for VRAIL
    LHRAIL          = 226,  // Horizontal rail on land (E-W)
    RAIL_STUB       = 226,  // Alias for LHRAIL
    RAIL_H          = 226,
    LVRAIL          = 227,  // Vertical rail on land (N-S)
    RAIL_V          = 227,
    LVRAIL2         = 228,  // Corner North-East
    LVRAIL3         = 229,  // Corner South-East
    LVRAIL4         = 230,  // Corner South-West
    LVRAIL5         = 231,  // Corner North-West
    LVRAIL6         = 232,  // T-junction North
    LVRAIL7         = 233,  // T-junction East
    LVRAIL8         = 234,  // T-junction South
    LVRAIL9         = 235,  // T-junction West
    LVRAIL10        = 236,  // 4-way rail intersection
    RAIL_CROSS      = 236,
    HRAILROAD       = 237,  // Horizontal rail crossing vertical road
    VRAILROAD       = 238,  // Vertical rail crossing horizontal road
    LASTRAIL        = 238,

    // Residential Zones (240..422) - Canonical micropolis.h
    RESBASE         = 240,  // Vacant 3x3 residential zone base (240..248)
    FREEZ           = 244,  // Vacant 3x3 residential zone center (240 + 4)
    HOUSE           = 249,  // Small single-tile houses (249..260)
    LHTHR           = 249,
    HOUSE1          = 249,
    HOUSE2          = 250,
    HOUSE3          = 251,
    HOUSE4          = 252,
    HOUSE5          = 253,
    HOUSE6          = 254,
    HOUSE7          = 255,
    HOUSE8          = 256,
    HOUSE9          = 257,
    HHTHR           = 260,
    RZB             = 265,  // First 3x3 residential building center (261..269)
    RES_L1          = 265,  // 3x3 residential centers (aligned on 265 + 9*k)
    RES_L2          = 283,
    RES_L3          = 301,
    RES_L4          = 319,
    RES_L5          = 337,
    RES_L6          = 355,
    RES_L7          = 373,
    RES_L8          = 400,
    HOSPITALBASE    = 405,  // 3x3 Hospital base (405..413)
    HOSPITAL        = 409,  // 3x3 Hospital center (405 + 4)
    CHURCHBASE      = 414,  // 3x3 Church base (414..422)
    CHURCH          = 418,  // 3x3 Church center (414 + 4)
    LASTRES         = 422,

    // Commercial Zones (423..611) - Canonical micropolis.h
    COMBASE         = 423,  // Vacant 3x3 commercial zone base (423..431)
    COMCLR          = 427,  // Vacant 3x3 commercial zone center (423 + 4)
    COM_EMPTY       = 427,  // Alias for COMCLR
    CZB             = 436,  // First 3x3 commercial building center (432..440)
    COM_L1          = 436,  // 3x3 commercial centers (aligned on 436 + 9*k)
    COM_L2          = 454,
    COM_L3          = 472,
    COM_L4          = 490,
    COM_L5          = 517,
    COM_L6          = 544,
    COM_L7          = 571,
    COM_L8          = 607,
    LASTCOM         = 611,

    // Industrial Zones (612..692) - Canonical micropolis.h
    // 4 densities x 2 visual styles = 8 3x3 industrial buildings (centers 625 + 9*k)
    INDBASE         = 612,  // Vacant 3x3 industrial zone base (612..620)
    INDCLR          = 616,  // Vacant 3x3 industrial zone center (612 + 4)
    IND_EMPTY       = 616,  // Alias for INDCLR
    IZB             = 625,  // First 3x3 industrial building center (621..629)
    IND_L1          = 625,  // Style 0, density 1 (621..629)
    IND_L2          = 634,  // Style 0, density 2 (630..638)
    IND_L3          = 643,  // Style 0, density 3 (639..647)
    IND_L4          = 652,  // Style 0, density 4 (648..656)
    IND_L5          = 661,  // Style 1, density 1 (657..665)
    IND_L6          = 670,  // Style 1, density 2 (666..674)
    IND_L7          = 679,  // Style 1, density 3 (675..683)
    IND_L8          = 688,  // Style 1, density 4 (684..692)
    LASTIND         = 692,

    // Static chimney tiles swapped by setSmoke() when unpowered/powered
    IND_SMOKE_ST0   = 621,  // Style 0, density 1 top-left  (x-1, y-1)
    IND_SMOKE_ST2   = 641,  // Style 0, density 3 top-right (x+1, y-1)
    IND_SMOKE_ST3   = 649,  // Style 0, density 4 top-mid   (x+0, y-1)
    IND_SMOKE_ST6   = 676,  // Style 1, density 3 top-mid   (x+0, y-1)
    IND_SMOKE_ST7   = 686,  // Style 1, density 4 top-right (x+1, y-1)

    // Special Zones & Civic Infrastructure (693..826) - Canonical micropolis.h
    PORTBASE        = 693,  // 4x4 Seaport base (693..708, 16 tiles)
    SEAPORT         = 693,  // Alias for PORTBASE
    PORT            = 698,  // 4x4 Seaport center (693 + 5)
    PORT_CENTER     = 698,
    LASTPORT        = 708,

    AIRPORTBASE     = 709,  // 6x6 Airport base (709..744, 36 tiles)
    AIRPORT         = 716,  // 6x6 Airport center (709 + 7)
    AIRPORT_CENTER  = 716,

    COALBASE        = 745,  // 4x4 Coal Power Plant base (745..760, 16 tiles)
    POWERPLANT      = 750,  // 4x4 Coal Power Plant center (745 + 5)
    COAL_CENTER     = 750,
    LASTPOWERPLANT  = 760,

    FIRESTBASE      = 761,  // 3x3 Fire Station base (761..769, 9 tiles)
    FIRESTATION     = 765,  // 3x3 Fire Station center (761 + 4)
    FIRE_CENTER     = 765,

    POLICESTBASE    = 770,  // 3x3 Police Station base (770..778, 9 tiles)
    POLICESTATION   = 774,  // 3x3 Police Station center (770 + 4)
    POLICE_CENTER   = 774,

    STADIUMBASE     = 779,  // 4x4 Empty Stadium base (779..794, 16 tiles)
    STADIUM         = 784,  // 4x4 Empty Stadium center (779 + 5)
    STADIUM_CENTER  = 784,

    FULLSTADIUMBASE = 795,  // 4x4 Full Stadium base (795..810, 16 tiles)
    FULLSTADIUM     = 800,  // 4x4 Full Stadium center (795 + 5)

    NUCLEARBASE     = 811,  // 4x4 Nuclear Power Plant base (811..826, 16 tiles)
    NUCLEAR         = 816,  // 4x4 Nuclear Power Plant center (811 + 5)
    NUCLEAR_CENTER  = 816,
    LASTZONE        = 826,

    // Animated & Special Effect Tiles (827..959) - Canonical micropolis.h
    LIGHTNINGBOLT   = 827,  // Unpowered zone flash indicator

    HBRDG0          = 828,  // Horizontal drawbridge frames (828..831)
    HBRDG1          = 829,
    HBRDG2          = 830,
    HBRDG3          = 831,
    HBRDG_END       = 832,

    RADAR           = 832,  // Airport radar rotating dish (832..839)
    RADAR0          = 832,
    RADAR1          = 833,
    RADAR2          = 834,
    RADAR3          = 835,
    RADAR4          = 836,
    RADAR5          = 837,
    RADAR6          = 838,
    RADAR7          = 839,
    LASTRADAR       = 839,

    FOUNTAIN        = 840,  // Animated park fountain (840..843)
    INDBASE2        = 844,
    TELEBASE        = 844,
    TELELAST        = 851,

    SMOKEBASE       = 852,  // Industrial smoke puff animation (852..859, 884..915)
    LASTSMOKE       = 859,
    INDSMOKE_EXT    = 884,  // Extended industrial smoke frames (884..915)
    LASTINDSMOKE    = 915,

    TINYEXP         = 860,  // Small explosion animation frames (860..867)
    SOMETINYEXP     = 864,
    LASTTINYEXP     = 867,
    TINYEXPLAST     = 883,

    COALSMOKE1      = 916,  // Coal power plant smoke animations (916..931)
    COALSMOKE2      = 920,
    COALSMOKE3      = 924,
    COALSMOKE4      = 928,
    LASTCOALSMOKE   = 931,

    FOOTBALLGAME1   = 932,  // Stadium game animation frames (932..947)
    FOOTBALLGAME2   = 940,
    LASTFOOTBALL    = 947,

    VBRDG0          = 948,  // Vertical drawbridge frames (948..951)
    VBRDG1          = 949,
    VBRDG2          = 950,
    VBRDG3          = 951,
    VBRDG_END       = 952,

    NUKESWIRL1      = 952,  // Nuclear swirl animation frames (952..955)
    NUKESWIRL2      = 953,
    NUKESWIRL3      = 954,
    NUKESWIRL4      = 955,
    LASTNUKESWIRL   = 955,

    TILE_COUNT      = 960   // Standard Micropolis tileset tile count
};

// -----------------------------------------------------------------------------
// Backward Compatibility Typedef and Legacy Constants
// -----------------------------------------------------------------------------
typedef MapTileCharacters TileID;

static constexpr TileID TILE_DIRT           = DIRT;
static constexpr TileID TILE_RIVER          = RIVER;
static constexpr TileID TILE_REDGE          = REDGE;
static constexpr TileID TILE_CHANNEL        = CHANNEL;
static constexpr TileID TILE_TREEBASE       = TREEBASE;
static constexpr TileID TILE_WOODS_END      = WOODS_END;
static constexpr TileID TILE_RUBBLE         = RUBBLE;
static constexpr TileID TILE_FLOOD          = FLOOD;
static constexpr TileID TILE_RADTILE        = RADTILE;
static constexpr TileID TILE_FIRE           = FIRE;
static constexpr TileID TILE_ROADBASE       = ROADBASE;
static constexpr TileID TILE_POWERBASE      = POWERBASE;
static constexpr TileID TILE_RAILBASE       = RAILBASE;
static constexpr TileID TILE_RESBASE        = RESBASE;
static constexpr TileID TILE_HOSPITAL       = HOSPITAL;
static constexpr TileID TILE_CHURCH         = CHURCH;
static constexpr TileID TILE_COMBASE        = COMBASE;
static constexpr TileID TILE_INDBASE        = INDBASE;
static constexpr TileID TILE_SEAPORT        = SEAPORT;
static constexpr TileID TILE_AIRPORT        = AIRPORT;
static constexpr TileID TILE_COALBASE       = COALBASE;
static constexpr TileID TILE_NUCLEAR        = NUCLEAR;
static constexpr TileID TILE_FIRESTATION    = FIRESTATION;
static constexpr TileID TILE_POLICESTATION  = POLICESTATION;
static constexpr TileID TILE_STADIUM        = STADIUM;
static constexpr TileID TILE_PARKBASE       = PARKBASE;

// -----------------------------------------------------------------------------
// Tile Classification and Inspection Inline Helpers
// -----------------------------------------------------------------------------
inline bool isWater(uint16_t tile) {
    uint16_t tid = tile & TILE_MASK;
    return (tid >= RIVER && tid <= 20) || (tid >= FLOOD && tid <= LASTFLOOD);
}

inline bool isTree(uint16_t tile) {
    uint16_t tid = tile & TILE_MASK;
    return (tid >= TREEBASE && tid <= WOODS_HIGH);
}

inline bool isPark(uint16_t tile) {
    uint16_t tid = tile & TILE_MASK;
    return (tid >= WOODS2 && tid <= WOODS5) ||
           (tid >= FOUNTAIN && tid <= FOUNTAIN + 3);
}

inline bool isRubble(uint16_t tile) {
    uint16_t tid = tile & TILE_MASK;
    return (tid >= RUBBLE && tid <= LASTRUBBLE);
}

inline bool isWaterBridge(uint16_t tile) {
    uint16_t tid = tile & TILE_MASK;
    return tid == HBRIDGE || tid == VBRIDGE ||
           tid == BRWH || tid == BRWV ||
           (tid >= HBRDG0 && tid <= HBRDG3) ||
           (tid >= VBRDG0 && tid <= VBRDG3) ||
           tid == HPOWER || tid == VPOWER ||
           tid == HRAIL || tid == VRAIL;
}

inline bool isRoad(uint16_t tile) {
    uint16_t tid = tile & TILE_MASK;
    return (tid >= ROADBASE && tid <= LASTROAD) ||
           (tid >= HBRDG0 && tid <= HBRDG3) ||
           (tid >= VBRDG0 && tid <= VBRDG3) ||
           tid == HRAILROAD || tid == VRAILROAD;
}

inline bool isWire(uint16_t tile) {
    uint16_t tid = tile & TILE_MASK;
    return (tid >= POWERBASE && tid <= LASTPOWER) ||
           tid == HROADPOWER || tid == VROADPOWER;
}

inline bool isRail(uint16_t tile) {
    uint16_t tid = tile & TILE_MASK;
    return (tid >= RAILBASE && tid <= LASTRAIL) ||
           tid == RAILHPOWERV || tid == RAILVPOWERH;
}

inline bool isResidential(uint16_t tile) {
    uint16_t tid = tile & TILE_MASK;
    return (tid >= RESBASE && tid <= LASTRES);
}

inline bool isCommercial(uint16_t tile) {
    uint16_t tid = tile & TILE_MASK;
    return (tid >= COMBASE && tid <= LASTCOM);
}

inline bool isIndustrial(uint16_t tile) {
    uint16_t tid = tile & TILE_MASK;
    return (tid >= INDBASE && tid <= LASTIND);
}

inline bool isIndSmoke(uint16_t tile) {
    uint16_t tid = tile & TILE_MASK;
    return (tid >= SMOKEBASE && tid <= LASTSMOKE) ||
           (tid >= INDSMOKE_EXT && tid <= LASTINDSMOKE);
}

inline bool isSpecialZone(uint16_t tile) {
    uint16_t tid = tile & TILE_MASK;
    return (tid >= PORTBASE && tid <= LASTZONE);
}

inline bool isZone(uint16_t tile) {
    return (tile & ZONEBIT) != 0;
}

// -----------------------------------------------------------------------------
// Tools and Costs
// -----------------------------------------------------------------------------
enum SimTool : uint8_t {
    TOOL_NONE           = 0,
    TOOL_BULLDOZER      = 1,    // Cost: $1
    TOOL_ROAD           = 2,    // Cost: $10 ($20 over water)
    TOOL_POWERLINE      = 3,    // Cost: $5  ($10 over water)
    TOOL_RAIL           = 4,    // Cost: $20 ($40 over water)
    TOOL_PARK           = 5,    // Cost: $10
    TOOL_RESIDENTIAL    = 6,    // Cost: $100
    TOOL_COMMERCIAL     = 7,    // Cost: $100
    TOOL_INDUSTRIAL     = 8,    // Cost: $100
    TOOL_POLICE         = 9,    // Cost: $500
    TOOL_POLICESTATION  = 9,    // Alias
    TOOL_FIRE           = 10,   // Cost: $500
    TOOL_FIRESTATION    = 10,   // Alias
    TOOL_STADIUM        = 11,   // Cost: $3000
    TOOL_SEAPORT        = 12,   // Cost: $3000
    TOOL_COAL_POWER     = 13,   // Cost: $3000
    TOOL_NUCLEAR_POWER  = 14,   // Cost: $5000
    TOOL_AIRPORT        = 15,   // Cost: $10000
    TOOL_QUERY          = 16,   // Cost: Free (inspect)
    TOOL_UNDO           = 17    // Cost: Free (undo last tool action once)
};

// Tool cost lookup table
inline int32_t getToolCost(SimTool tool) {
    switch (tool) {
        case TOOL_BULLDOZER:     return 1;
        case TOOL_ROAD:          return 10;
        case TOOL_POWERLINE:     return 5;
        case TOOL_RAIL:          return 20;
        case TOOL_PARK:          return 10;
        case TOOL_RESIDENTIAL:   return 100;
        case TOOL_COMMERCIAL:    return 100;
        case TOOL_INDUSTRIAL:    return 100;
        case TOOL_POLICE:        return 500;
        case TOOL_FIRE:          return 500;
        case TOOL_STADIUM:       return 3000;
        case TOOL_SEAPORT:       return 3000;
        case TOOL_COAL_POWER:    return 3000;
        case TOOL_NUCLEAR_POWER: return 5000;
        case TOOL_AIRPORT:       return 10000;
        case TOOL_UNDO:          return 0;
        default:                 return 0;
    }
}

// -----------------------------------------------------------------------------
// Traffic Source Zone Types (Micropolis traffic.cpp)
// -----------------------------------------------------------------------------
enum ZoneType : uint8_t {
    ZT_COMMERCIAL  = 0,
    ZT_INDUSTRIAL  = 1,
    ZT_RESIDENTIAL = 2
};

// -----------------------------------------------------------------------------
// Dynamic Sprites (Canonical Micropolis sprite.cpp)
// Pixel coordinate space: 1 tile = 16x16 px (1920 x 1600 world pixels)
// -----------------------------------------------------------------------------
enum SpriteType : uint8_t {
    SPRITE_NOTUSED    = 0,
    SPRITE_TRAIN      = 1,  // 32x32, frames 1..5
    SPRITE_HELICOPTER = 2,  // 32x32, frames 1..8
    SPRITE_AIRPLANE   = 3,  // 48x48, frames 1..11
    SPRITE_SHIP       = 4,  // 48x48, frames 1..8
    SPRITE_MONSTER    = 5,  // 48x48, frames 1..16
    SPRITE_TORNADO    = 6,  // 48x48, frames 1..3
    SPRITE_EXPLOSION  = 7,  // 48x48, frames 1..6
    SPRITE_BUS        = 8,  // 32x32, frames 1..5
    SPRITE_COUNT      = 9
};

static constexpr int MAX_SPRITES = 16;

struct SimSprite {
    SpriteType type;
    uint8_t    frame;       // 0 = inactive/destroyed, 1..N = active frame
    int16_t    x;           // World pixel X (0..WORLD_X*16 - 1)
    int16_t    y;           // World pixel Y (0..WORLD_Y*16 - 1)
    int16_t    width;       // Sprite width in pixels (32 or 48)
    int16_t    height;      // Sprite height in pixels (32 or 48)
    int16_t    xOffset;     // Draw offset X (-width / 2)
    int16_t    yOffset;     // Draw offset Y (-height / 2)
    int16_t    xHot;        // Hotspot offset X
    int16_t    yHot;        // Hotspot offset Y
    int16_t    origX;       // Origin pixel X
    int16_t    origY;       // Origin pixel Y
    int16_t    destX;       // Destination pixel X
    int16_t    destY;       // Destination pixel Y
    int16_t    count;       // Lifetime / state counter
    int16_t    soundCount;  // Effect interval counter
    int16_t    dir;         // Heading direction
    int16_t    newDir;      // Target heading direction
    int16_t    step;        // Walk / animation step
    int16_t    flag;        // State flag (e.g., monster returning)
    int16_t    control;     // -1 = AI control
    int16_t    turn;        // Turn delta
    int16_t    accel;       // Acceleration
    int16_t    speed;       // Speed
};

// -----------------------------------------------------------------------------
// Simulation Game State
// -----------------------------------------------------------------------------
struct CityStats {
    int32_t totalFunds;       // Available cash ($)
    int32_t totalPop;         // Estimated population
    int32_t resPop;           // Residential count
    int32_t comPop;           // Commercial count
    int32_t indPop;           // Industrial count
    
    int16_t resValve;         // Residential Demand (-2000 .. +2000)
    int16_t comValve;         // Commercial Demand  (-2000 .. +2000)
    int16_t indValve;         // Industrial Demand  (-2000 .. +2000)
    
    int16_t cityTax;          // Tax Rate (0 .. 20%)
    int16_t roadPercent;      // Road maintenance budget (0 .. 100%)
    int16_t policePercent;    // Police maintenance budget (0 .. 100%)
    int16_t firePercent;      // Fire maintenance budget (0 .. 100%)
    
    int32_t cityTime;         // Simulation tick counter
    uint16_t year;            // Current Year (starts 1900)
    uint8_t  month;           // Month (0..11)
    
    int16_t cityScore;        // City evaluation score (0..1000)
    int16_t cityClass;        // Village, Town, City, Capital, Metropolis, Megalopolis
    
    int16_t powerPlantsCoal;  // Number of active coal plants
    int16_t powerPlantsNuclear; // Number of active nuclear plants
    bool    powerShortage;    // True if demand exceeds capacity
    int16_t trafficAverage;   // Average traffic density across active roads (0..240)
};

// -----------------------------------------------------------------------------
// Canonical Micropolis Message Numbers (from micropolis.h / message.cpp)
// -----------------------------------------------------------------------------
enum MessageNumber : int16_t {
    MESSAGE_NONE                        = 0,
    MESSAGE_NEED_MORE_RESIDENTIAL       = 1,  // More residential zones needed.
    MESSAGE_NEED_MORE_COMMERCIAL        = 2,  // More commercial zones needed.
    MESSAGE_NEED_MORE_INDUSTRIAL        = 3,  // More industrial zones needed.
    MESSAGE_NEED_MORE_ROADS             = 4,  // More roads required.
    MESSAGE_NEED_MORE_RAILS             = 5,  // Inadequate rail system.
    MESSAGE_NEED_ELECTRICITY            = 6,  // Build a Power Plant.
    MESSAGE_NEED_STADIUM                = 7,  // Residents demand a Stadium.
    MESSAGE_NEED_SEAPORT                = 8,  // Industry requires a Sea Port.
    MESSAGE_NEED_AIRPORT                = 9,  // Commerce requires an Airport.
    MESSAGE_HIGH_POLLUTION              = 10, // Pollution very high.
    MESSAGE_HIGH_CRIME                  = 11, // Crime very high.
    MESSAGE_TRAFFIC_JAMS                = 12, // Frequent traffic jams reported.
    MESSAGE_NEED_FIRE_STATION           = 13, // Citizens demand a Fire Department.
    MESSAGE_NEED_POLICE_STATION         = 14, // Citizens demand a Police Department.
    MESSAGE_BLACKOUTS_REPORTED          = 15, // Blackouts reported. Check power map.
    MESSAGE_TAX_TOO_HIGH                = 16, // Citizens upset. The tax rate is too high.
    MESSAGE_ROAD_NEEDS_FUNDING          = 17, // Roads deteriorating, due to lack of funds.
    MESSAGE_FIRE_STATION_NEEDS_FUNDING  = 18, // Fire departments need funding.
    MESSAGE_POLICE_NEEDS_FUNDING        = 19, // Police departments need funding.
    MESSAGE_FIRE_REPORTED               = 20, // Fire reported !
    MESSAGE_MONSTER_SIGHTED             = 21, // A Monster has been sighted !!
    MESSAGE_TORNADO_SIGHTED             = 22, // Tornado reported !!
    MESSAGE_EARTHQUAKE                  = 23, // Major earthquake reported !!!
    MESSAGE_PLANE_CRASHED               = 24, // A plane has crashed !
    MESSAGE_SHIP_CRASHED                = 25, // Shipwreck reported !
    MESSAGE_TRAIN_CRASHED               = 26, // A train crashed !
    MESSAGE_HELICOPTER_CRASHED          = 27, // A helicopter crashed !
    MESSAGE_HIGH_UNEMPLOYMENT           = 28, // Unemployment rate is high.
    MESSAGE_NO_MONEY                    = 29, // YOUR CITY HAS GONE BROKE!
    MESSAGE_FIREBOMBING                 = 30, // Firebombing reported !
    MESSAGE_NEED_MORE_PARKS             = 31, // Need more parks.
    MESSAGE_EXPLOSION_REPORTED          = 32, // Explosion detected !
    MESSAGE_NOT_ENOUGH_FUNDS            = 33, // Insufficient funds to build that.
    MESSAGE_BULLDOZE_AREA_FIRST         = 34, // Area must be bulldozed first.
    MESSAGE_REACHED_TOWN                = 35, // Population has reached 2,000.
    MESSAGE_REACHED_CITY                = 36, // Population has reached 10,000.
    MESSAGE_REACHED_CAPITAL             = 37, // Population has reached 50,000.
    MESSAGE_REACHED_METROPOLIS          = 38, // Population has reached 100,000.
    MESSAGE_REACHED_MEGALOPOLIS         = 39, // Population has reached 500,000.
    MESSAGE_NOT_ENOUGH_POWER            = 40, // Brownouts, build another Power Plant.
    MESSAGE_HEAVY_TRAFFIC               = 41, // Heavy Traffic reported.
    MESSAGE_FLOODING_REPORTED           = 42, // Flooding reported !!
    MESSAGE_NUCLEAR_MELTDOWN            = 43, // A Nuclear Meltdown has occurred !!!
    MESSAGE_RIOTS_REPORTED              = 44, // They're rioting in the streets !!
    MESSAGE_STARTED_NEW_CITY            = 45, // Started a New City.
    MESSAGE_LOADED_SAVED_CITY           = 46, // Restored a Saved City.
    MESSAGE_SCENARIO_WON                = 47, // You won the scenario!
    MESSAGE_SCENARIO_LOST               = 48, // You lost the scenario!
    MESSAGE_LAST                        = 48
};

typedef void (*MessageCallback)(MessageNumber mesgNum, int16_t x, int16_t y, bool picture, bool important);

// -----------------------------------------------------------------------------
// Annual Budget Summary (Canonical Micropolis budget.cpp)
// -----------------------------------------------------------------------------
struct BudgetSummary {
    int32_t taxFund;        // Projected / collected annual tax revenue
    int32_t roadFund;       // Required annual road + rail maintenance
    int32_t fireFund;       // Required annual fire station maintenance
    int32_t policeFund;     // Required annual police station maintenance
    int32_t roadSpend;      // Planned / actual road spend
    int32_t fireSpend;      // Planned / actual fire spend
    int32_t policeSpend;    // Planned / actual police spend
    int32_t cashFlow;       // taxFund - (roadSpend + fireSpend + policeSpend)
    int16_t roadEffect;     // Effective road maintenance (0..32)
    int16_t fireEffect;     // Effective fire coverage (0..1000)
    int16_t policeEffect;   // Effective police coverage (0..1000)
    bool    autoBudget;     // Auto-apply annual budget without modal pause
    bool    budgetPending;  // True when year-end budget awaits user approval
};
