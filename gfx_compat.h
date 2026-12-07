#pragma once

// =============================================================================
// Shared Graphics Compatibility Header (ESP32-S3 LovyanGFX & ESP32-P4 M5GFX)
// Prevents duplicate LovyanGFX header inclusion when building with M5GFX.
// =============================================================================
//
#ifdef BOARD_HAS_SDMMC  //pins_ardino.h in m5unitpoep4
    #include <M5GFX.h>
    #if __has_include(<M5UnitPoEP4DisplayOut.h>)
        #include <M5UnitPoEP4DisplayOut.h>
        using AppDisplay = M5UnitPoEP4DisplayOut;
    #else
        #include <M5UnitPoEP4HDMI.h>
        using AppDisplay = M5UnitPoEP4HDMI;
    #endif
#else
    #include <LovyanGFX.hpp>
#endif
