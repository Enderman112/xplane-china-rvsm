#define GL_SILENCE_DEPRECATION 1

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

#include <XPLMPlugin.h>
#include <XPLMProcessing.h>
#include <XPLMDataAccess.h>
#include <XPLMDisplay.h>
#include <XPLMGraphics.h>
#include <XPLMMenus.h>
#include <XPLMUtilities.h>

#if APL
#include <OpenGL/gl.h>
#else
#include <GL/gl.h>
#endif

#include "airspace.h"
#include "state.h"
#include "rvsm_table_data.h"
#include "ascii_font_data.h"
#include "assets_embedded.h"

// ---------------------------------------------------------------------------
// Panel layout (boxels). The table background is pre-rendered at 2x into
// data/table.png; only live values are drawn here.

static const float kAccent[3] = {53 / 255.0f, 195 / 255.0f, 232 / 255.0f};
static const float kBg[3] = {14 / 255.0f, 22 / 255.0f, 33 / 255.0f};

struct Texture {
    unsigned int id = 0;
    int w = 0;
    int h = 0;
};

static XPLMWindowID gWindow = nullptr;
static XPLMFlightLoopID gFlightLoop = nullptr;
static XPLMMenuID gMenu = nullptr;
static int gMenuItem = -1;
static XPLMCommandRef gCommand = nullptr;

static bool gVisible = false;
static int gPanelLeft = 0;
static int gPanelTop = 0;
static bool gUserMoved = false;
static RvsmAutoState gAuto;
static const FirInfo* gFir = nullptr;
static float gHeading = 0.0f;
static double gAltFt = 0.0;
static bool gAirborne = false;
static bool gStdPressure = true;

// The panel is authored in a fixed 760x690 "UI" space. When the user resizes
// the window, the whole layout is uniformly scaled and letterboxed.
static float gScale = 1.0f;
static float gOffX = 0.0f;
static float gOffY = 0.0f;
static float gWinW = (float)kUiW;
static float gWinH = (float)kUiH;

static Texture gTableTex;
static Texture gFontTex;
static bool gTexturesTried = false;

static XPLMDataRef drLat = nullptr;
static XPLMDataRef drLon = nullptr;
static XPLMDataRef drHeading = nullptr;
static XPLMDataRef drAlt = nullptr;
static XPLMDataRef drCockpitAlt = nullptr;
static XPLMDataRef drStdPressure = nullptr;
static XPLMDataRef drAgl = nullptr;
static XPLMDataRef drOnGround = nullptr;
static XPLMDataRef drPaused = nullptr;
static XPLMDataRef drElevation = nullptr;

static void logLine(const char* msg) {
    XPLMDebugString("[ChinaRVSM] ");
    XPLMDebugString(msg);
    XPLMDebugString("\n");
}

// ---------------------------------------------------------------------------
// Texture loading

static void ensureTextures() {
    if (gTexturesTried) return;
    gTexturesTried = true;
    stbi_set_flip_vertically_on_load(0);

    struct Item {
        Texture* tex;
        const char* name;
        const unsigned char* data;
        unsigned int size;
    };
    const Item items[2] = {
        {&gTableTex, "table", kTablePng, kTablePngSize},
        {&gFontTex, "ascii", kAsciiPng, kAsciiPngSize},
    };
    for (int i = 0; i < 2; ++i) {
        int w = 0, h = 0, n = 0;
        unsigned char* px = stbi_load_from_memory(
            items[i].data, (int)items[i].size, &w, &h, &n, 4);
        if (!px) {
            logLine((std::string("failed to decode ") + items[i].name).c_str());
            continue;
        }
        int id = 0;
        XPLMGenerateTextureNumbers(&id, 1);
        XPLMBindTexture2d(id, 0);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA,
                     GL_UNSIGNED_BYTE, px);
        stbi_image_free(px);
        items[i].tex->id = (unsigned int)id;
        items[i].tex->w = w;
        items[i].tex->h = h;
        logLine((std::string("loaded ") + items[i].name).c_str());
    }
}

// ---------------------------------------------------------------------------
// Tiny immediate-mode drawing helpers (window coords are boxels, top-left
// origin for our layout, converted to the bottom-left GL origin here).

static void layoutFor(int width, int height) {
    gWinW = (float)width;
    gWinH = (float)height;
    gScale = std::min(gWinW / (float)kUiW, gWinH / (float)kUiH);
    if (gScale <= 0.0f) gScale = 1.0f;
    gOffX = (gWinW - (float)kUiW * gScale) * 0.5f;
    gOffY = (gWinH - (float)kUiH * gScale) * 0.5f;
}

static void rect(float x, float yTop, float w, float h,
                 float r, float g, float b, float a) {
    XPLMSetGraphicsState(0, 0, 0, 0, 1, 0, 0);
    glDisable(GL_TEXTURE_2D);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glColor4f(r, g, b, a);
    const float x0 = gOffX + x * gScale;
    const float y0 = gWinH - (gOffY + yTop * gScale);
    const float x1 = x0 + w * gScale;
    const float y1 = y0 - h * gScale;
    glBegin(GL_QUADS);
    glVertex2f(x0, y1);
    glVertex2f(x1, y1);
    glVertex2f(x1, y0);
    glVertex2f(x0, y0);
    glEnd();
}

static int nextGlyph(const char*& p) {
    const unsigned char c = (unsigned char)*p;
    if (c == 0) return -1;
    if (c == 0xC2 && (unsigned char)p[1] == 0xB0) { p += 2; return 95; } // degree
    if (c == 0xC2 && (unsigned char)p[1] == 0xB7) { p += 2; return 96; } // middle dot
    if (c == 0xE2 && (unsigned char)p[1] == 0x80 &&
        (unsigned char)p[2] == 0x93) { p += 3; return 97; }              // en dash
    ++p;
    return kAsciiMap[c];
}

static float textWidth(const char* text, float size) {
    float width = 0.0f;
    const char* p = text;
    while (true) {
        int g = nextGlyph(p);
        if (g < 0) break;
        if (g < 98) width += kAsciiAdvance[g] * size;
        else width += 0.45f * size;
    }
    return width;
}

static void text(float x, float centerY, float size,
                 float r, float g, float b, float a, const char* str) {
    if (!gFontTex.id) return;
    XPLMSetGraphicsState(0, 1, 0, 0, 1, 0, 0);
    XPLMBindTexture2d((int)gFontTex.id, 0);
    glEnable(GL_TEXTURE_2D);
    glColor4f(r, g, b, a);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    const float pxSize = size * gScale;
    const float scale = pxSize / (float)kAsciiPix;
    const float pad = kAsciiPad * scale;
    const float cell = kAsciiCell * scale;
    const float topGl =
        gWinH - (gOffY + (centerY - size * 0.5f) * gScale);
    float pen = gOffX + x * gScale;
    const char* p = str;
    while (true) {
        int gi = nextGlyph(p);
        if (gi < 0) break;
        if (gi < 98) {
            const int cx = gi % kAsciiGrid;
            const int cy = gi / kAsciiGrid;
            const float u0 = (float)(cx * kAsciiCell) / (float)kAsciiW;
            const float v0 = (float)(cy * kAsciiCell) / (float)kAsciiH;
            const float u1 = (float)((cx + 1) * kAsciiCell) / (float)kAsciiW;
            const float v1 = (float)((cy + 1) * kAsciiCell) / (float)kAsciiH;
            const float x0 = pen - pad;
            const float gyTop = topGl - pad;
            const float gyBot = gyTop - cell;
            const float gx1 = x0 + cell;
            glBegin(GL_QUADS);
            glTexCoord2f(u0, v0); glVertex2f(x0, gyTop);
            glTexCoord2f(u1, v0); glVertex2f(gx1, gyTop);
            glTexCoord2f(u1, v1); glVertex2f(gx1, gyBot);
            glTexCoord2f(u0, v1); glVertex2f(x0, gyBot);
            glEnd();
            pen += kAsciiAdvance[gi] * pxSize;
        } else {
            pen += 0.45f * pxSize;
        }
    }
    glDisable(GL_TEXTURE_2D);
}

// ---------------------------------------------------------------------------
// Window visibility / panel state

static void setPanelVisible(bool visible);

static void updateMenuCheck() {
    if (gMenu && gMenuItem >= 0) {
        XPLMCheckMenuItem(gMenu, gMenuItem,
                          gVisible ? xplm_Menu_Checked : xplm_Menu_Unchecked);
    }
}

static void setPanelVisible(bool visible) {
    if (!gWindow) return;
    gVisible = visible;
    XPLMSetWindowIsVisible(gWindow, visible ? 1 : 0);
    if (visible && !gUserMoved) {
        // X-Plane can ignore geometry requested while the window was hidden;
        // re-apply it now that it is visible.
        XPLMSetWindowGeometry(gWindow, gPanelLeft, gPanelTop,
                              gPanelLeft + kUiW, gPanelTop - kUiH);
    }
    updateMenuCheck();
}

static void toggleUser() {
    if (gVisible) {
        setPanelVisible(false);
        rvsmOnUserHide(gAuto);
    } else {
        setPanelVisible(true);
        rvsmOnUserShow(gAuto);
    }
}

// ---------------------------------------------------------------------------
// Drawing

static void drawOverlay() {
    if (!gVisible) return;

    int dir = (gHeading >= 0.0f && gHeading < 180.0f) ? 0 : 1;

    // Highlight the applicable heading column header.
    rect((float)kColX[dir] + 1, (float)kHeaderTop + 1,
         (float)kColW - 2, (float)kHeaderH - 2,
         kAccent[0], kAccent[1], kAccent[2], 0.10f);
    rect((float)kColX[dir] + 1, (float)kHeaderTop + 1,
         (float)kColW - 2, 2.0f, kAccent[0], kAccent[1], kAccent[2], 0.55f);

    // Highlight the nearest flight level, but only when the aircraft is close
    // enough to it that the row is meaningful.
    bool rowHighlight = false;
    int row = 0;
    const RvsmLevel* levels = dir == 0 ? kEastLevels : kWestLevels;
    const int count = dir == 0 ? 22 : 23;
    if (gAltFt > 0.0) {
        const double meters = gAltFt * 0.3048;
        double best = 1e9;
        for (int i = 0; i < count; ++i) {
            const double diff = std::fabs((double)levels[i].meters - meters);
            if (diff < best) { best = diff; row = i; }
        }
        rowHighlight = best <= 150.0;
    }
    if (rowHighlight) {
        const float y = (float)kTableTop + row * kRowH + 1;
        rect((float)kColX[dir] + 1, y, (float)kColW - 2, (float)kRowH - 1,
             kAccent[0], kAccent[1], kAccent[2], 0.13f);
        rect((float)kColX[dir] - 6, y, 3.0f, (float)kRowH - 1,
             49 / 255.0f, 165 / 255.0f, 196 / 255.0f, 0.9f);
    }

    char buf[64];
    int hdg = (int)std::lround(gHeading) % 360;
    if (hdg < 0) hdg += 360;
    std::snprintf(buf, sizeof(buf), "%03d\u00b0", hdg);
    text(88.0f, 74.0f, 12.5f, 1, 1, 1, 1, buf);

    const long altM = std::lround(gAltFt * 0.3048 / 10.0) * 10;
    const long altFt = std::lround(gAltFt / 10.0) * 10;
    std::snprintf(buf, sizeof(buf), "%ld m / %ld ft", altM, altFt);
    text(252.0f, 74.0f, 12.5f, 1, 1, 1, 1, buf);
    text(410.0f, 74.0f, 9.0f, 0.62f, 0.72f, 0.78f, 1.0f,
         gStdPressure ? "STD" : "QNH");

    text(512.0f, 74.0f, 11.5f, 0.90f, 0.95f, 1.0f, 1.0f,
         dir == 0 ? "000\u00b0-179\u00b0" : "180\u00b0-359\u00b0");

    std::snprintf(buf, sizeof(buf), "FIR %s \u00b7 %s",
                  gFir ? gFir->code : "--",
                  gAuto.autoShown ? "AUTO" : "MANUAL");
    const float w = textWidth(buf, 9.5f);
    text(740.0f - w, 660.0f, 9.5f, 120 / 255.0f, 140 / 255.0f,
         160 / 255.0f, 1.0f, buf);
}

static void drawWindow(XPLMWindowID window, void* /*refcon*/) {
    ensureTextures();

    int wl = 0, wt = 0, wr = 0, wb = 0;
    XPLMGetWindowGeometry(window, &wl, &wt, &wr, &wb);
    layoutFor(wr - wl, wt - wb);
    const float w = gWinW;
    const float h = gWinH;

    // Solid backdrop so the rounded window corners do not show through.
    XPLMSetGraphicsState(0, 0, 0, 0, 1, 0, 0);
    glDisable(GL_TEXTURE_2D);
    glColor4f(kBg[0], kBg[1], kBg[2], 1.0f);
    glBegin(GL_QUADS);
    glVertex2f(0, 0); glVertex2f(w, 0);
    glVertex2f(w, h); glVertex2f(0, h);
    glEnd();

    if (gTableTex.id) {
        const float x0 = gOffX;
        const float x1 = gOffX + (float)kUiW * gScale;
        const float yTop = h - gOffY;
        const float yBot = h - (gOffY + (float)kUiH * gScale);
        XPLMSetGraphicsState(0, 1, 0, 0, 1, 0, 0);
        XPLMBindTexture2d((int)gTableTex.id, 0);
        glEnable(GL_TEXTURE_2D);
        glColor4f(1, 1, 1, 1);
        glBegin(GL_QUADS);
        glTexCoord2f(0, 0); glVertex2f(x0, yTop);
        glTexCoord2f(1, 0); glVertex2f(x1, yTop);
        glTexCoord2f(1, 1); glVertex2f(x1, yBot);
        glTexCoord2f(0, 1); glVertex2f(x0, yBot);
        glEnd();
    } else {
        text(20.0f, 300.0f, 12.0f, 1, 0.5f, 0.4f, 1,
             "Missing data/table.png - reinstall the plugin");
    }

    drawOverlay();
    glDisable(GL_TEXTURE_2D);
}

// ---------------------------------------------------------------------------
// Mouse: drag the panel by its title bar, close via the baked X glyph.

static bool gDragging = false;
static int gDragDX = 0;
static int gDragDY = 0;

static int mouseCallback(XPLMWindowID window, int x, int y,
                         XPLMMouseStatus status, void* /*refcon*/) {
    int wl = 0, wt = 0, wr = 0, wb = 0;
    XPLMGetWindowGeometry(window, &wl, &wt, &wr, &wb);
    const int ww = wr - wl;
    const int wh = wt - wb;
    layoutFor(ww, wh);

    // X-Plane's documentation says modern windows get global desktop boxels,
    // but some builds hand back window-local boxels. Compare against the real
    // global mouse location and accept whichever matches.
    int mx = 0, my = 0;
    XPLMGetMouseLocationGlobal(&mx, &my);
    const bool isGlobal =
        (std::abs(x - mx) <= 2 && std::abs(y - my) <= 2);
    const int lx = isGlobal ? x - wl : x;
    const int ly = isGlobal ? y - wb : y;
    const float ux = (lx - gOffX) / gScale;
    const float uy = (float)kUiH - (ly - gOffY) / gScale;

    char dbg[256];
    std::snprintf(dbg, sizeof(dbg),
                  "mouse %s raw=%d,%d global=%d,%d geom=%d,%d,%d,%d "
                  "local=%d,%d ui=%.1f,%.1f",
                  isGlobal ? "global" : "local", x, y, mx, my,
                  wl, wt, wr, wb, lx, ly, ux, uy);
    logLine(dbg);

    if (status == xplm_MouseDown) {
        // The baked close glyph is centred at (kUiW-25, 18) in UI space.
        const float dx = ux - (float)(kUiW - 25);
        const float dy = uy - 18.0f;
        if (dx * dx + dy * dy <= 15 * 15) {
            setPanelVisible(false);
            rvsmOnUserHide(gAuto);
            return 1;
        }
        if (uy <= (float)kTitleBarH) {
            gDragging = true;
            gDragDX = lx;
            gDragDY = ly;
            return 1;
        }
    } else if (status == xplm_MouseDrag && gDragging) {
        XPLMGetMouseLocationGlobal(&mx, &my);
        const int left = mx - gDragDX;
        const int bottom = my - gDragDY;
        XPLMSetWindowGeometry(window, left, bottom + wh, left + ww, bottom);
        gUserMoved = true;
        return 1;
    } else if (status == xplm_MouseUp) {
        const bool wasDragging = gDragging;
        gDragging = false;
        return wasDragging ? 1 : 0;
    }
    return 0;
}

static XPLMCursorStatus cursorCallback(XPLMWindowID, int, int, void*) {
    return xplm_CursorDefault;
}

static int wheelCallback(XPLMWindowID window, int, int, int wheel,
                         int clicks, void*) {
    if (!gVisible || wheel != 0 || clicks == 0) return 0;

    int wl = 0, wt = 0, wr = 0, wb = 0;
    XPLMGetWindowGeometry(window, &wl, &wt, &wr, &wb);
    const int oldW = wr - wl;
    const int oldH = wt - wb;
    const float factor = clicks > 0 ? 1.08f : 0.92f;
    int newW = (int)std::lround((float)oldW * factor);
    int newH = (int)std::lround((float)newW * (float)kUiH / (float)kUiW);
    newW = std::max(608, std::min(1216, newW));
    newH = std::max(552, std::min(1104, newH));
    if (newW == oldW && newH == oldH) return 1;

    const int cx = (wl + wr) / 2;
    const int cy = (wt + wb) / 2;
    XPLMSetWindowGeometry(window, cx - newW / 2, cy + newH / 2,
                          cx + newW / 2, cy - newH / 2);
    gUserMoved = true;
    return 1;
}

static void keyCallback(XPLMWindowID, char, XPLMKeyFlags, char, void*, int) {}

static int rightClickCallback(XPLMWindowID, int, int, XPLMMouseStatus, void*) {
    return 0;
}

// ---------------------------------------------------------------------------
// Per-frame update

static void updateState() {
    if (!gWindow) return;
    if (drPaused && XPLMGetDatai(drPaused)) return;

    if (drLat) {
        const double lat = XPLMGetDatad(drLat);
        const double lon = drLon ? XPLMGetDatad(drLon) : 0.0;
        gFir = rvsmFindFir(lat, lon);
    }
    if (drHeading) gHeading = XPLMGetDataf(drHeading);
    // Prefer the cockpit altimeter so the number matches what the pilot sees.
    // At RVSM levels the altimeter is set to STD, so this equals the pressure
    // altitude used by the level table.
    if (drCockpitAlt) {
        const float cockpit = XPLMGetDataf(drCockpitAlt);
        if (cockpit > 0.0f) gAltFt = cockpit;
        else if (drAlt) gAltFt = XPLMGetDatad(drAlt);
    } else if (drAlt) {
        gAltFt = XPLMGetDatad(drAlt);
    }
    if (drStdPressure) gStdPressure = XPLMGetDatai(drStdPressure) != 0;

    bool onGround = true;
    if (drOnGround) {
        onGround = XPLMGetDatai(drOnGround) != 0;
    } else if (drElevation) {
        onGround = XPLMGetDatad(drElevation) < 30.0;
    }
    float agl = 0.0f;
    if (drAgl) agl = XPLMGetDataf(drAgl);
    gAirborne = !onGround && agl > 12.0f;

    const RvsmAutoAction action = rvsmUpdateAuto(gAuto, gFir != nullptr, gAirborne);
    if (action.show) {
        if (!gVisible) {
            setPanelVisible(true);
        } else {
            // Already open by hand; do not turn it into an auto-owned panel.
            gAuto.autoShown = false;
        }
    }
    if (action.hide && gVisible) {
        setPanelVisible(false);
    }
}

static float flightLoopCallback(float, float, int, void*) {
    updateState();
    return 0.2f;
}

// ---------------------------------------------------------------------------
// Menu / command

static int commandHandler(XPLMCommandRef, XPLMCommandPhase phase, void*) {
    if (phase == xplm_CommandBegin) toggleUser();
    return 1;
}

// ---------------------------------------------------------------------------
// Plugin lifecycle

PLUGIN_API int XPluginStart(char* outName, char* outSig, char* outDesc) {
    std::strcpy(outName, "China RVSM Flight Levels");
    std::strcpy(outSig, "cn.rvsm.flightlevels");
    std::strcpy(outDesc,
                "Shows the CAAC RVSM metric flight level table when flying in "
                "Chinese FIRs.");

    drLat = XPLMFindDataRef("sim/flightmodel/position/latitude");
    drLon = XPLMFindDataRef("sim/flightmodel/position/longitude");
    drHeading = XPLMFindDataRef("sim/flightmodel/position/true_psi");
    drAlt = XPLMFindDataRef("sim/flightmodel2/position/pressure_altitude");
    drCockpitAlt =
        XPLMFindDataRef("sim/cockpit2/gauges/indicators/altitude_ft_pilot");
    drStdPressure = XPLMFindDataRef(
        "sim/cockpit2/gauges/actuators/barometer_setting_is_std_pilot");
    drAgl = XPLMFindDataRef("sim/flightmodel/position/y_agl");
    drOnGround = XPLMFindDataRef("sim/flightmodel/failures/onground_any");
    drPaused = XPLMFindDataRef("sim/time/paused");
    drElevation = XPLMFindDataRef("sim/flightmodel/position/elevation");

    if (!drLat || !drLon || !drAlt) {
        logLine("required datarefs missing");
        return 0;
    }

    int sl = 0, st = 0, sr = 0, sb = 0;
    XPLMGetScreenBoundsGlobal(&sl, &st, &sr, &sb);
    // Put the window at the bottom-left of X-Plane's desktop. Some
    // multi-monitor/scaled setups ignore geometry requested for a hidden
    // window and draw it at (0,0); asking for exactly that makes drawing and
    // hit-testing agree. The panel can be dragged from its title bar later.
    int left = sl;
    int top = sb + kUiH;
    gPanelLeft = left;
    gPanelTop = top;

    XPLMCreateWindow_t params;
    std::memset(&params, 0, sizeof(params));
    params.structSize = sizeof(params);
    params.left = left;
    params.top = top;
    params.right = left + kUiW;
    params.bottom = top - kUiH;
    // Create visible once so X-Plane realises the geometry, then hide below.
    params.visible = 1;
    params.drawWindowFunc = drawWindow;
    params.handleMouseClickFunc = mouseCallback;
    params.handleKeyFunc = keyCallback;
    params.handleCursorFunc = cursorCallback;
    params.handleMouseWheelFunc = wheelCallback;
    params.handleRightClickFunc = rightClickCallback;
    params.refcon = nullptr;
    params.decorateAsFloatingWindow =
        xplm_WindowDecorationSelfDecoratedResizable;
    params.layer = xplm_WindowLayerFloatingWindows;

    gWindow = XPLMCreateWindowEx(&params);
    if (!gWindow) {
        logLine("could not create window");
        return 0;
    }
    XPLMSetWindowPositioningMode(gWindow, xplm_WindowPositionFree, -1);
    XPLMSetWindowResizingLimits(gWindow, 608, 552, 1216, 1104);
    // Setting the positioning mode can re-centre the window, so set the
    // geometry afterwards.
    XPLMSetWindowGeometry(gWindow, left, top, left + kUiW, top - kUiH);
    int gw = 0, gt = 0, gr = 0, gb = 0;
    XPLMGetWindowGeometry(gWindow, &gw, &gt, &gr, &gb);
    char geomLog[256];
    std::snprintf(geomLog, sizeof(geomLog),
                  "screen=%d,%d,%d,%d requested=%d,%d,%d,%d actual=%d,%d,%d,%d",
                  sl, st, sr, sb, left, top, left + kUiW, top - kUiH,
                  gw, gt, gr, gb);
    logLine(geomLog);
    XPLMSetWindowTitle(gWindow, "China RVSM");
    XPLMSetWindowIsVisible(gWindow, 0);

    gCommand = XPLMCreateCommand("ChinaRVSM/toggle",
                                 "Show or hide the China RVSM flight level table");
    if (gCommand) {
        XPLMRegisterCommandHandler(gCommand, commandHandler, 1, nullptr);
    }

    gMenu = XPLMFindPluginsMenu();
    if (gMenu && gCommand) {
        gMenuItem = XPLMAppendMenuItemWithCommand(
            gMenu, "\u4e2d\u56fd RVSM \u9ad8\u5ea6\u5c42\u8868\uff08\u663e\u793a/\u9690\u85cf\uff09",
            gCommand);
        updateMenuCheck();
    }

    XPLMCreateFlightLoop_t fl;
    std::memset(&fl, 0, sizeof(fl));
    fl.structSize = sizeof(fl);
    fl.phase = xplm_FlightLoop_Phase_BeforeFlightModel;
    fl.callbackFunc = flightLoopCallback;
    fl.refcon = nullptr;
    gFlightLoop = XPLMCreateFlightLoop(&fl);
    if (gFlightLoop) XPLMScheduleFlightLoop(gFlightLoop, 0.2f, 1);

    logLine("started");
    return 1;
}

PLUGIN_API void XPluginStop(void) {
    if (gFlightLoop) {
        XPLMDestroyFlightLoop(gFlightLoop);
        gFlightLoop = nullptr;
    }
    if (gCommand) {
        XPLMUnregisterCommandHandler(gCommand, commandHandler, 1, nullptr);
        gCommand = nullptr;
    }
    if (gMenu && gMenuItem >= 0) {
        XPLMRemoveMenuItem(gMenu, gMenuItem);
        gMenuItem = -1;
    }
    if (gWindow) {
        XPLMDestroyWindow(gWindow);
        gWindow = nullptr;
    }
    gTableTex.id = 0;
    gFontTex.id = 0;
    logLine("stopped");
}

PLUGIN_API void XPluginEnable(void) {}
PLUGIN_API void XPluginDisable(void) {}

PLUGIN_API void XPluginReceiveMessage(XPLMPluginID, int, void*) {}
