#pragma once

#include <Arduino.h>
#include <stdint.h>
#include <string.h>
#include <freertos/FreeRTOS.h>
#include <freertos/portmacro.h>
#include "EspUsbHost.h"
#include "gfx_compat.h"

// =============================================================================
// ESP32-P4 USB Host HID Mouse Driver & Zero-Flicker Backbuffer Cursor Compositor
// Compatible with EspUsbHost v2.x (v2.11.1+ callback API & background task)
//
// Plan B Architecture:
//   - A clean full-screen 1920x1080 PSRAM LGFX_Sprite (`screenSprite`) always
//     holds the cursor-free frame (HUD + Toolbar + Viewport + Minimap + Modals).
//   - Presenting any dirty rectangle temporarily stamps the 24x24 arrow directly
//     into `screenSprite`'s PSRAM buffer, blits the clipped rect to `lcd` in ONE
//     atomic pushSprite, and immediately restores the 24x24 backup (~2 us).
//   - Moving the cursor pushes a SINGLE union bounding-box rectangle covering
//     both old & new cursor positions -> zero erase-before-draw flicker and
//     zero `lcd.readRect()` stalls!
// =============================================================================

struct MouseState {
    int16_t x;
    int16_t y;
    bool    leftDown;
    bool    rightDown;
    bool    middleDown;
    bool    leftPressed;
    bool    leftReleased;
    bool    rightPressed;
    bool    rightReleased;
    int16_t wheelDelta;
    bool    moved;
    bool    connected;
};

class P4UsbMouse {
public:
    static constexpr int CURSOR_W         = 24;
    static constexpr int CURSOR_H         = 24;
    static constexpr int UNION_MAX_EXTENT = 128;

    P4UsbMouse(int16_t screenW = 1920, int16_t screenH = 1080)
        : scrW(screenW),
          scrH(screenH),
          curX(screenW / 2),
          curY(screenH / 2),
          rawButtons(0),
          prevPolledButtons(0),
          prevPolledX(screenW / 2),
          prevPolledY(screenH / 2),
          pendingWheel(0),
          deviceSeen(false),
          presentedX(screenW / 2),
          presentedY(screenH / 2),
          hasPresented(false),
          mux(portMUX_INITIALIZER_UNLOCKED) {}

    bool init(int16_t screenW, int16_t screenH) {
        portENTER_CRITICAL(&mux);
        scrW = screenW;
        scrH = screenH;
        curX = screenW / 2;
        curY = screenH / 2;
        prevPolledX = curX;
        prevPolledY = curY;
        rawButtons = 0;
        prevPolledButtons = 0;
        pendingWheel = 0;
        deviceSeen = false;
        portEXIT_CRITICAL(&mux);

        presentedX = curX;
        presentedY = curY;
        hasPresented = false;
        activeInstance() = this;

        // EspUsbHost v2.x callback-based API (background FreeRTOS task, no task() polling)
        usb.onMouse(onMouseTrampoline);
        EspUsbHostConfig hostConfig;
        hostConfig.port = ESP_USB_HOST_PORT_FULL_SPEED;

        bool ok = usb.begin(hostConfig);
        if (!ok) {
            Serial.println("[USB Mouse] EspUsbHost::begin() failed!");
        } else {
            Serial.println("[USB Mouse] EspUsbHost v2 started (background task active).");
        }
        return ok;
    }

    // Return atomic edge-detected snapshot for main loop (EspUsbHost v2 updates in background)
    void poll(MouseState& out) {
        portENTER_CRITICAL(&mux);
        int16_t x   = curX;
        int16_t y   = curY;
        uint8_t btn = rawButtons;
        int16_t whl = pendingWheel;
        pendingWheel = 0;
        bool conn   = deviceSeen;
        portEXIT_CRITICAL(&mux);

        bool lNow  = (btn & 0x01) != 0;
        bool rNow  = (btn & 0x02) != 0;
        bool mNow  = (btn & 0x04) != 0;
        bool lPrev = (prevPolledButtons & 0x01) != 0;
        bool rPrev = (prevPolledButtons & 0x02) != 0;

        out.x             = x;
        out.y             = y;
        out.leftDown      = lNow;
        out.rightDown     = rNow;
        out.middleDown    = mNow;
        out.leftPressed   = (lNow && !lPrev);
        out.leftReleased  = (!lNow && lPrev);
        out.rightPressed  = (rNow && !rPrev);
        out.rightReleased = (!rNow && rPrev);
        out.wheelDelta    = whl;
        out.moved         = (x != prevPolledX || y != prevPolledY);
        out.connected     = conn;

        prevPolledButtons = btn;
        prevPolledX = x;
        prevPolledY = y;
    }

    // -------------------------------------------------------------------------
    // Plan B: Zero-Flicker Backbuffer Presentation (No lcd.readRect()!)
    // Stamps the 24x24 arrow into clean `backbuf` only for the duration of the
    // clipped pushSprite to `lcd`, then restores the 24x24 patch in `backbuf`.
    // -------------------------------------------------------------------------
    void presentRect(LGFX_Sprite& backbuf, LovyanGFX& lcd, int rx, int ry, int rw, int rh) {
        if (!clipToScreen(rx, ry, rw, rh)) return;

        if (!hasPresented) {
            presentedX = curX;
            presentedY = curY;
            hasPresented = true;
        }

        // Only stamp cursor if it overlaps the dirty rectangle
        bool overlaps = (presentedX < rx + rw) && (presentedX + CURSOR_W > rx) &&
                        (presentedY < ry + rh) && (presentedY + CURSOR_H > ry);

        int16_t sw = 0, sh = 0;
        if (overlaps) {
            stampOnBackbuffer(backbuf, presentedX, presentedY, sw, sh);
        }

        blitClipped(backbuf, lcd, rx, ry, rw, rh);

        if (overlaps && sw > 0 && sh > 0) {
            restoreBackbuffer(backbuf, presentedX, presentedY, sw, sh);
        }
    }

    // Present cursor movement from (presentedX, presentedY) -> (newX, newY)
    // Uses a single atomic union-rect blit when old & new positions are close.
    void presentCursorMove(LGFX_Sprite& backbuf, LovyanGFX& lcd, int16_t newX, int16_t newY) {
        if (newX < 0) newX = 0;
        if (newY < 0) newY = 0;
        if (newX >= scrW) newX = scrW - 1;
        if (newY >= scrH) newY = scrH - 1;

        if (!hasPresented) {
            presentedX = newX;
            presentedY = newY;
            hasPresented = true;
            presentRect(backbuf, lcd, newX, newY, CURSOR_W, CURSOR_H);
            return;
        }

        if (newX == presentedX && newY == presentedY) return;

        int oldX = presentedX;
        int oldY = presentedY;

        int ux0 = (oldX < newX) ? oldX : newX;
        int uy0 = (oldY < newY) ? oldY : newY;
        int ux1 = ((oldX > newX) ? oldX : newX) + CURSOR_W;
        int uy1 = ((oldY > newY) ? oldY : newY) + CURSOR_H;
        if (ux1 > scrW) ux1 = scrW;
        if (uy1 > scrH) uy1 = scrH;
        int uw = ux1 - ux0;
        int uh = uy1 - uy0;

        presentedX = newX;
        presentedY = newY;

        if (uw <= UNION_MAX_EXTENT && uh <= UNION_MAX_EXTENT) {
            // Single atomic blit: erases old cursor & draws new cursor simultaneously!
            int16_t sw = 0, sh = 0;
            stampOnBackbuffer(backbuf, newX, newY, sw, sh);
            blitClipped(backbuf, lcd, ux0, uy0, uw, uh);
            if (sw > 0 && sh > 0) {
                restoreBackbuffer(backbuf, newX, newY, sw, sh);
            }
        } else {
            // Far jump: restore clean old patch, then stamp & push new patch
            int ox = oldX, oy = oldY, ow = CURSOR_W, oh = CURSOR_H;
            if (clipToScreen(ox, oy, ow, oh)) {
                blitClipped(backbuf, lcd, ox, oy, ow, oh);
            }
            int nx = newX, ny = newY, nw = CURSOR_W, nh = CURSOR_H;
            if (clipToScreen(nx, ny, nw, nh)) {
                int16_t sw = 0, sh = 0;
                stampOnBackbuffer(backbuf, newX, newY, sw, sh);
                blitClipped(backbuf, lcd, nx, ny, nw, nh);
                if (sw > 0 && sh > 0) {
                    restoreBackbuffer(backbuf, newX, newY, sw, sh);
                }
            }
        }
    }

    int16_t getPresentedX() const { return presentedX; }
    int16_t getPresentedY() const { return presentedY; }

private:
    static P4UsbMouse*& activeInstance() {
        static P4UsbMouse* inst = nullptr;
        return inst;
    }

    bool clipToScreen(int& x, int& y, int& w, int& h) const {
        if (x < 0) { w += x; x = 0; }
        if (y < 0) { h += y; y = 0; }
        if (x + w > scrW) w = scrW - x;
        if (y + h > scrH) h = scrH - y;
        return (w > 0 && h > 0);
    }

    static void blitClipped(LGFX_Sprite& backbuf, LovyanGFX& lcd, int rx, int ry, int rw, int rh) {
        lcd.startWrite();
        lcd.setClipRect(rx, ry, rw, rh);
        backbuf.pushSprite(&lcd, 0, 0);
        lcd.clearClipRect();
        lcd.endWrite();
    }

    // High-visibility 24x24 white arrow with crisp black outline (0=trans, 1=black, 2=white)
    // Writes directly to 16-bit PSRAM backbuffer (0x0000 and 0xFFFF are byte-order symmetric).
    void stampOnBackbuffer(LGFX_Sprite& backbuf, int16_t x, int16_t y, int16_t& outW, int16_t& outH) {
        static const uint8_t kArrow[CURSOR_H][CURSOR_W] = {
            {1,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
            {1,2,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
            {1,2,2,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
            {1,2,2,2,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
            {1,2,2,2,2,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
            {1,2,2,2,2,2,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
            {1,2,2,2,2,2,2,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
            {1,2,2,2,2,2,2,2,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
            {1,2,2,2,2,2,2,2,2,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
            {1,2,2,2,2,2,2,2,2,2,1,0,0,0,0,0,0,0,0,0,0,0,0,0},
            {1,2,2,2,2,2,2,2,2,2,2,1,0,0,0,0,0,0,0,0,0,0,0,0},
            {1,2,2,2,2,2,2,2,2,2,2,2,1,0,0,0,0,0,0,0,0,0,0,0},
            {1,2,2,2,2,2,2,2,2,2,2,2,2,1,0,0,0,0,0,0,0,0,0,0},
            {1,2,2,2,2,2,2,2,2,2,2,2,2,2,1,0,0,0,0,0,0,0,0,0},
            {1,2,2,2,2,2,2,2,2,1,1,1,1,1,1,1,0,0,0,0,0,0,0,0},
            {1,2,2,2,2,2,1,2,2,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
            {1,2,2,2,2,1,0,1,2,2,1,0,0,0,0,0,0,0,0,0,0,0,0,0},
            {1,2,2,2,1,0,0,1,2,2,1,0,0,0,0,0,0,0,0,0,0,0,0,0},
            {1,2,2,1,0,0,0,0,1,2,2,1,0,0,0,0,0,0,0,0,0,0,0,0},
            {1,2,1,0,0,0,0,0,1,2,2,1,0,0,0,0,0,0,0,0,0,0,0,0},
            {1,1,0,0,0,0,0,0,0,1,2,2,1,0,0,0,0,0,0,0,0,0,0,0},
            {0,0,0,0,0,0,0,0,0,1,2,2,1,0,0,0,0,0,0,0,0,0,0,0},
            {0,0,0,0,0,0,0,0,0,0,1,2,1,0,0,0,0,0,0,0,0,0,0,0},
            {0,0,0,0,0,0,0,0,0,0,0,1,1,0,0,0,0,0,0,0,0,0,0,0}
        };

        uint16_t* buf = (uint16_t*)backbuf.getBuffer();
        int bw = backbuf.width();
        int bh = backbuf.height();
        if (!buf || x < 0 || y < 0 || x >= bw || y >= bh) {
            outW = 0;
            outH = 0;
            return;
        }

        outW = (x + CURSOR_W <= bw) ? (int16_t)CURSOR_W : (int16_t)(bw - x);
        outH = (y + CURSOR_H <= bh) ? (int16_t)CURSOR_H : (int16_t)(bh - y);

        for (int16_t dy = 0; dy < outH; dy++) {
            uint16_t* dstRow = buf + (int)(y + dy) * bw + x;
            uint16_t* savRow = backupBuf + (int)dy * (int)outW;
            memcpy(savRow, dstRow, (size_t)outW * sizeof(uint16_t));
            for (int16_t dx = 0; dx < outW; dx++) {
                uint8_t px = kArrow[dy][dx];
                if (px == 1)      dstRow[dx] = 0x0000;
                else if (px == 2) dstRow[dx] = 0xFFFF;
            }
        }
    }

    void restoreBackbuffer(LGFX_Sprite& backbuf, int16_t x, int16_t y, int16_t w, int16_t h) {
        uint16_t* buf = (uint16_t*)backbuf.getBuffer();
        int bw = backbuf.width();
        if (!buf) return;

        for (int16_t dy = 0; dy < h; dy++) {
            uint16_t* dstRow = buf + (int)(y + dy) * bw + x;
            const uint16_t* savRow = backupBuf + (int)dy * (int)w;
            memcpy(dstRow, savRow, (size_t)w * sizeof(uint16_t));
        }
    }

    // SFINAE wheel field extractor (compatible across EspUsbHost v2.x minor versions)
    template <typename T>
    static auto readWheel(const T& ev, int) -> decltype((int16_t)ev.wheel) {
        return (int16_t)ev.wheel;
    }
    template <typename T>
    static auto readWheel(const T& ev, long) -> decltype((int16_t)ev.scroll) {
        return (int16_t)ev.scroll;
    }
    template <typename T>
    static int16_t readWheel(const T&, ...) {
        return 0;
    }

    static void onMouseTrampoline(const EspUsbHostMouseEvent& event) {
        P4UsbMouse* self = activeInstance();
        if (self) {
            self->handleMouseEvent(event);
        }
    }

    void handleMouseEvent(const EspUsbHostMouseEvent& event) {
        int32_t dx = (int32_t)event.x;
        int32_t dy = (int32_t)event.y;
        int32_t absDx = (dx >= 0) ? dx : -dx;
        int32_t absDy = (dy >= 0) ? dy : -dy;
        int32_t scale = ((absDx + absDy) >= 12) ? 3 : 2;
        dx *= scale;
        dy *= scale;
        int16_t whl = readWheel(event, 0);
        
        portENTER_CRITICAL(&mux);
        deviceSeen = true;
        int32_t nx = (int32_t)curX + dx;
        int32_t ny = (int32_t)curY + dy;
        if (nx < 0) nx = 0;
        if (nx >= scrW) nx = scrW - 1;
        if (ny < 0) ny = 0;
        if (ny >= scrH) ny = scrH - 1;
        curX = (int16_t)nx;
        curY = (int16_t)ny;
        rawButtons = (uint8_t)event.buttons;
        pendingWheel += whl;
        portEXIT_CRITICAL(&mux);
    }

    EspUsbHost usb;
    int16_t scrW;
    int16_t scrH;
    int16_t curX;
    int16_t curY;
    uint8_t rawButtons;
    uint8_t prevPolledButtons;
    int16_t prevPolledX;
    int16_t prevPolledY;
    int16_t pendingWheel;
    bool    deviceSeen;

    int16_t      presentedX;
    int16_t      presentedY;
    bool         hasPresented;
    uint16_t     backupBuf[CURSOR_W * CURSOR_H];
    portMUX_TYPE mux;
};
