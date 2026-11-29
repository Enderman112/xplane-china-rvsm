#define GL_SILENCE_DEPRECATION 1

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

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

#ifndef GL_GENERATE_MIPMAP
#define GL_GENERATE_MIPMAP 0x8191
#endif
#ifndef GL_GENERATE_MIPMAP_HINT
#define GL_GENERATE_MIPMAP_HINT 0x8192
#endif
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

// The panel is drawn at absolute screen coordinates inside a window whose hit
// rectangle tracks the panel. X-Plane 12.4.4 keeps a moved modern window's GL
// origin at the screen origin, so drag/zoom update both gPanelX/gPanelY and the
// window geometry instead of relying on the window origin.
static int gPanelX = 0;          // panel bottom-left, global boxels
static int gPanelY = 0;
static float gZoom = 1.0f;       // 0.75 - 1.6
static bool gDragging = false;
static int gDragDX = 0;
static int gDragDY = 0;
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

static int panelW() { return (int)std::lround((float)kUiW * gZoom); }
static int panelH() { return (int)std::lround((float)kUiH * gZoom); }

// Highlight overlay. X-Plane 12.4.4 silently drops the colour quads this
// plugin used to draw over the table, so the highlight is composed into an
// RGBA texture and drawn through the same textured path as table.png.
static const int kHiScale = 2;
static Texture gHighlightTex;
static std::vector<unsigned char> gHiPixels;
static int gHiW = 0;
static int gHiH = 0;
static int gHiDir = 0;
static int gHiRow = 0;
static bool gHiRowOn = false;
static bool gHiDirty = true;
static bool gHiInit = false;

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
        glHint(GL_GENERATE_MIPMAP_HINT, GL_NICEST);
        glTexParameteri(GL_TEXTURE_2D, GL_GENERATE_MIPMAP, GL_TRUE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER,
                        GL_LINEAR_MIPMAP_LINEAR);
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

static void layoutForPanel() {
    gScale = gZoom;
    gWinW = (float)kUiW * gScale;
    gWinH = (float)kUiH * gScale;
    gOffX = 0.0f;
    gOffY = 0.0f;
}

static void rect(float x, float yTop, float w, float h,
                 float r, float g, float b, float a) {
    // Match BetterPushback's proven path: let XPLMSetGraphicsState own the
    // texture/blend state and never call glEnable/glBlendFunc here. Mixing
    // direct GL state changes with X-Plane's cached state made these quads
    // disappear in 12.4.4.
    XPLMSetGraphicsState(0, 0, 0, 0, 1, 0, 0);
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

// ---------------------------------------------------------------------------
// Highlight overlay texture

static void hiFill(int x, int y, int w, int h,
                   unsigned char r, unsigned char g, unsigned char b,
                   unsigned char a) {
    const int x0 = std::max(0, x * kHiScale);
    const int y0 = std::max(0, y * kHiScale);
    const int x1 = std::min(gHiW, (x + w) * kHiScale);
    const int y1 = std::min(gHiH, (y + h) * kHiScale);
    for (int yy = y0; yy < y1; ++yy) {
        unsigned char* p = &gHiPixels[((size_t)yy * (size_t)gHiW +
                                      (size_t)x0) * 4];
        for (int xx = x0; xx < x1; ++xx) {
            p[0] = r; p[1] = g; p[2] = b; p[3] = a;
            p += 4;
        }
    }
}

static void computeHighlight(int& dir, int& row, bool& rowHighlight) {
    dir = (gHeading >= 0.0f && gHeading < 180.0f) ? 0 : 1;
    row = 0;
    rowHighlight = false;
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
}

static void buildHighlightPixels(int dir, int row, bool rowHighlight) {
    if (gHiW == 0) {
        gHiW = kUiW * kHiScale;
        gHiH = kUiH * kHiScale;
        gHiPixels.assign((size_t)gHiW * (size_t)gHiH * 4, 0);
    } else {
        std::fill(gHiPixels.begin(), gHiPixels.end(), 0);
    }

    const int col = kColX[dir];
    hiFill(col + 1, kHeaderTop + 1, kColW - 2, kHeaderH - 2,
           53, 195, 232, 61);
    hiFill(col + 1, kHeaderTop + 1, kColW - 2, 2,
           53, 195, 232, 242);
    hiFill(col + 1, kHeaderTop + kHeaderH - 2, kColW - 2, 1,
           53, 195, 232, 140);

    if (rowHighlight) {
        const int y = kTableTop + row * kRowH + 1;
        hiFill(col + 1, y, kColW - 2, kRowH - 1, 53, 195, 232, 56);
        hiFill(col - 6, y, 4, kRowH - 1, 49, 165, 196, 255);
        hiFill(col + 1, y, kColW - 2, 1, 53, 195, 232, 179);
    }
    gHiDirty = true;
}

static void updateHighlight() {
    int dir = 0, row = 0;
    bool rowHighlight = false;
    computeHighlight(dir, row, rowHighlight);
    if (gHiInit && dir == gHiDir && row == gHiRow &&
        rowHighlight == gHiRowOn) {
        return;
    }
    buildHighlightPixels(dir, row, rowHighlight);
    gHiDir = dir;
    gHiRow = row;
    gHiRowOn = rowHighlight;
    gHiInit = true;

    char dbg[160];
    std::snprintf(dbg, sizeof(dbg),
                  "highlight dir=%d heading=%.1f altFt=%.1f row=%d on=%d",
                  dir, (double)gHeading, gAltFt, row,
                  rowHighlight ? 1 : 0);
    logLine(dbg);
}

static void uploadHighlightTexture() {
    if (!gHiDirty || gHiW == 0) return;
    XPLMSetGraphicsState(0, 1, 0, 0, 0, 0, 0);
    if (!gHighlightTex.id) {
        int id = 0;
        XPLMGenerateTextureNumbers(&id, 1);
        gHighlightTex.id = (unsigned int)id;
        gHighlightTex.w = gHiW;
        gHighlightTex.h = gHiH;
        XPLMBindTexture2d(id, 0);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, gHiW, gHiH, 0, GL_RGBA,
                     GL_UNSIGNED_BYTE, gHiPixels.data());
    } else {
        XPLMBindTexture2d((int)gHighlightTex.id, 0);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, gHiW, gHiH, GL_RGBA,
                        GL_UNSIGNED_BYTE, gHiPixels.data());
    }
    gHiDirty = false;
}

static void drawHighlightTexture() {
    if (!gHighlightTex.id || gHiDirty) return;
    XPLMSetGraphicsState(0, 1, 0, 0, 1, 0, 0);
    XPLMBindTexture2d((int)gHighlightTex.id, 0);
    glEnable(GL_TEXTURE_2D);
    glColor4f(1, 1, 1, 1);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    const float x0 = gOffX;
    const float x1 = gOffX + (float)kUiW * gScale;
    const float yTop = gWinH - gOffY;
    const float yBot = gWinH - (gOffY + (float)kUiH * gScale);
    glBegin(GL_QUADS);
    glTexCoord2f(0, 0); glVertex2f(x0, yTop);
    glTexCoord2f(1, 0); glVertex2f(x1, yTop);
    glTexCoord2f(1, 1); glVertex2f(x1, yBot);
    glTexCoord2f(0, 1); glVertex2f(x0, yBot);
    glEnd();
    glDisable(GL_TEXTURE_2D);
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
static void drawWindow(XPLMWindowID window, void* refcon);
static int mouseCallback(XPLMWindowID window, int x, int y,
                         XPLMMouseStatus status, void* refcon);
static XPLMCursorStatus cursorCallback(XPLMWindowID window, int x, int y,
                                       void* refcon);
static int wheelCallback(XPLMWindowID window, int x, int y, int wheel,
                         int clicks, void* refcon);
static int rightClickCallback(XPLMWindowID window, int x, int y,
                              XPLMMouseStatus status, void* refcon);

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
    updateMenuCheck();
}

// Keep the OS window's hit rectangle over the panel. The drawing itself is
// done at absolute screen coordinates, because X-Plane 12.4.4 keeps a modern
// window's GL origin at the screen origin even when the window is moved.
static void syncWindowGeometry() {
    if (!gWindow) return;
    XPLMSetWindowGeometry(gWindow, gPanelX, gPanelY + panelH(),
                          gPanelX + panelW(), gPanelY);
}

static void applyZoom(float factor) {
    if (!gWindow) return;
    const float nz = std::max(0.75f, std::min(gZoom * factor, 1.6f));
    if (std::fabs(nz - gZoom) < 0.001f) return;

    const int cx = gPanelX + panelW() / 2;
    const int cy = gPanelY + panelH() / 2;
    gZoom = nz;
    int sl = 0, st = 0, sr = 0, sb = 0;
    XPLMGetScreenBoundsGlobal(&sl, &st, &sr, &sb);
    gPanelX = cx - panelW() / 2;
    gPanelY = cy - panelH() / 2;
    gPanelX = std::max(sl, std::min(gPanelX, sr - panelW()));
    gPanelY = std::max(sb, std::min(gPanelY, st - panelH()));
    syncWindowGeometry();

    char dbg[128];
    std::snprintf(dbg, sizeof(dbg), "zoom %.2f panel=%d,%d %dx%d",
                  (double)gZoom, gPanelX, gPanelY, panelW(), panelH());
    logLine(dbg);
}

static bool createPanelWindow() {
    if (gWindow) {
        XPLMDestroyWindow(gWindow);
        gWindow = nullptr;
    }

    XPLMCreateWindow_t params;
    std::memset(&params, 0, sizeof(params));
    params.structSize = sizeof(params);
    params.left = gPanelX;
    params.top = gPanelY + panelH();
    params.right = gPanelX + panelW();
    params.bottom = gPanelY;
    params.visible = gVisible ? 1 : 0;
    params.drawWindowFunc = drawWindow;
    params.handleMouseClickFunc = mouseCallback;
    params.handleCursorFunc = cursorCallback;
    params.handleMouseWheelFunc = wheelCallback;
    params.handleRightClickFunc = rightClickCallback;
    params.refcon = nullptr;
    params.decorateAsFloatingWindow = xplm_WindowDecorationSelfDecorated;
    params.layer = xplm_WindowLayerFloatingWindows;

    gWindow = XPLMCreateWindowEx(&params);
    if (!gWindow) {
        logLine("could not create window");
        return false;
    }
    XPLMSetWindowTitle(gWindow, "China RVSM");
    XPLMSetWindowIsVisible(gWindow, gVisible ? 1 : 0);

    char geomLog[256];
    std::snprintf(geomLog, sizeof(geomLog),
                  "window=%d,%d,%d,%d panel=%d,%d zoom=%.2f visible=%d",
                  gPanelX, gPanelY + panelH(), gPanelX + panelW(), gPanelY,
                  gPanelX, gPanelY,
                  (double)gZoom, gVisible ? 1 : 0);
    logLine(geomLog);
    return true;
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

    const int dir = gHiDir;

    // Zoom buttons in the title bar (X-Plane's macOS trackpad scroll does not
    // produce handleMouseWheelFunc events for plugin windows).
    const float zoomY = 18.0f;
    const float zoomX[2] = {(float)kUiW - 70.0f, (float)kUiW - 46.0f};
    for (int i = 0; i < 2; ++i) {
        rect(zoomX[i] - 10.0f, zoomY - 10.0f, 20.0f, 20.0f,
             kAccent[0], kAccent[1], kAccent[2], 0.16f);
        rect(zoomX[i] - 10.0f, zoomY - 10.0f, 20.0f, 1.0f,
             kAccent[0], kAccent[1], kAccent[2], 0.55f);
    }
    {
        const char* minus = "-";
        const char* plus = "+";
        text(zoomX[0] - textWidth(minus, 15.0f) * 0.5f, zoomY, 15.0f,
             0.85f, 0.93f, 1.0f, 1.0f, minus);
        text(zoomX[1] - textWidth(plus, 15.0f) * 0.5f, zoomY, 15.0f,
             0.85f, 0.93f, 1.0f, 1.0f, plus);
    }

    char buf[64];
    int hdg = (int)std::lround(gHeading) % 360;
    if (hdg < 0) hdg += 360;
    std::snprintf(buf, sizeof(buf), "%03d\u00b0", hdg);
    text(88.0f, 74.0f, 12.5f,
         gHiRowOn ? kAccent[0] : 1.0f,
         gHiRowOn ? kAccent[1] : 1.0f,
         gHiRowOn ? kAccent[2] : 1.0f, 1.0f, buf);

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

static void drawWindow(XPLMWindowID /*window*/, void* /*refcon*/) {
    ensureTextures();

    layoutForPanel();
    updateHighlight();
    uploadHighlightTexture();
    const float w = gWinW;
    const float h = gWinH;

    // Draw at absolute screen coordinates. X-Plane's modern window GL origin
    // stays at (0,0) even after XPLMSetWindowGeometry(), so subtracting the
    // window origin here would make the panel stay at the bottom-left corner.
    glPushMatrix();
    glTranslatef((float)gPanelX, (float)gPanelY, 0.0f);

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

    drawHighlightTexture();
    drawOverlay();
    glDisable(GL_TEXTURE_2D);
    glPopMatrix();
}

// ---------------------------------------------------------------------------
// Mouse: drag the panel by its title bar, close via the baked X glyph.

static int mouseCallback(XPLMWindowID /*window*/, int x, int y,
                         XPLMMouseStatus status, void* /*refcon*/) {
    int wl = 0, wt = 0, wr = 0, wb = 0;
    XPLMGetWindowGeometry(gWindow, &wl, &wt, &wr, &wb);
    int mx = 0, my = 0;
    XPLMGetMouseLocationGlobal(&mx, &my);
    const bool isGlobal =
        (std::abs(x - mx) <= 2 && std::abs(y - my) <= 2);
    const int gx = isGlobal ? x : wl + x;
    const int gy = isGlobal ? y : wb + y;
    const float ux = (float)(gx - gPanelX) / gZoom;
    const float uy = (float)kUiH - (float)(gy - gPanelY) / gZoom;
    const bool inPanel =
        ux >= 0.0f && ux <= (float)kUiW && uy >= 0.0f && uy <= (float)kUiH;

    if (status == xplm_MouseDown) {
        char dbg[192];
        std::snprintf(dbg, sizeof(dbg),
                      "mouse %s raw=%d,%d global=%d,%d panel=%d,%d "
                      "ui=%.1f,%.1f in=%d",
                      isGlobal ? "global" : "local", x, y, mx, my,
                      gPanelX, gPanelY, (double)ux, (double)uy, inPanel ? 1 : 0);
        logLine(dbg);
    }

    auto nearButton = [&](float cx, float cy, float r) {
        const float dx = ux - cx;
        const float dy = uy - cy;
        return dx * dx + dy * dy <= r * r;
    };
    if (status == xplm_MouseDown &&
        nearButton((float)kUiW - 70.0f, 18.0f, 11.0f)) {
        applyZoom(0.9f);
        return 1;
    }
    if (status == xplm_MouseDown &&
        nearButton((float)kUiW - 46.0f, 18.0f, 11.0f)) {
        applyZoom(1.1f);
        return 1;
    }

    // The baked close glyph is centred at (kUiW-25, 18) in UI space.
    const float cdx = ux - (float)(kUiW - 25);
    const float cdy = uy - 18.0f;
    if (status == xplm_MouseDown && cdx * cdx + cdy * cdy <= 16 * 16) {
        setPanelVisible(false);
        rvsmOnUserHide(gAuto);
        return 1;
    }

    if (status == xplm_MouseDown && inPanel && uy <= 36.0f) {
        gDragging = true;
        gDragDX = gx - gPanelX;
        gDragDY = gy - gPanelY;
        return 1;
    }
    if (status == xplm_MouseDrag && gDragging) {
        int sl = 0, st = 0, sr = 0, sb = 0;
        XPLMGetScreenBoundsGlobal(&sl, &st, &sr, &sb);
        const int pw = panelW(), ph = panelH();
        gPanelX = std::max(sl, std::min(gx - gDragDX, sr - pw));
        gPanelY = std::max(sb, std::min(gy - gDragDY, st - ph));
        syncWindowGeometry();
        return 1;
    }
    if (status == xplm_MouseUp && gDragging) {
        gDragging = false;
        return 1;
    }
    return inPanel ? 1 : 0;
}

static XPLMCursorStatus cursorCallback(XPLMWindowID, int, int, void*) {
    return xplm_CursorDefault;
}

static int wheelCallback(XPLMWindowID, int, int, int wheel, int, void*) {
    if (wheel == 0) return 0;
    int mx = 0, my = 0;
    XPLMGetMouseLocationGlobal(&mx, &my);
    const float ux = (float)(mx - gPanelX) / gZoom;
    const float uy = (float)kUiH - (float)(my - gPanelY) / gZoom;
    if (ux < 0.0f || ux > (float)kUiW || uy < 0.0f || uy > (float)kUiH) {
        return 0;
    }

    const float factor = wheel > 0 ? 1.08f : 0.92f;
    const float nz = std::max(0.75f, std::min(gZoom * factor, 1.6f));
    if (std::fabs(nz - gZoom) < 0.001f) return 1;

    // Keep the point under the cursor fixed while the panel grows/shrinks.
    const float anchorX = (float)(mx - gPanelX) / gZoom;
    const float anchorY = (float)(my - gPanelY) / gZoom;
    gZoom = nz;
    int sl = 0, st = 0, sr = 0, sb = 0;
    XPLMGetScreenBoundsGlobal(&sl, &st, &sr, &sb);
    const int pw = panelW(), ph = panelH();
    gPanelX = (int)std::lround((float)mx - anchorX * gZoom);
    gPanelY = (int)std::lround((float)my - anchorY * gZoom);
    gPanelX = std::max(sl, std::min(gPanelX, sr - pw));
    gPanelY = std::max(sb, std::min(gPanelY, st - ph));
    syncWindowGeometry();
    char dbg[160];
    std::snprintf(dbg, sizeof(dbg), "wheel ui=%.1f,%.1f zoom=%.2f panel=%d,%d",
                  (double)ux, (double)uy, (double)gZoom, gPanelX, gPanelY);
    logLine(dbg);
    return 1;
}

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
    gZoom = 1.0f;
    gPanelX = sr - 16 - panelW();
    gPanelY = st - 16 - panelH();
    if (gPanelX < sl) gPanelX = sl;
    if (gPanelY < sb) gPanelY = sb;
    if (!createPanelWindow()) return 0;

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
