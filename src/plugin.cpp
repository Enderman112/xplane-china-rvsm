#define GL_SILENCE_DEPRECATION 1

// The SDK headers pull in <windows.h> before our platform block, so keep the
// min/max macros out of the way from the very first include.
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#endif

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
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
#include <CoreFoundation/CoreFoundation.h>
#include <OpenGL/gl.h>
#elif IBM
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <GL/gl.h>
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
#ifndef GL_CLAMP_TO_EDGE
#define GL_CLAMP_TO_EDGE 0x812F
#endif
#include "assets_embedded.h"

// ---------------------------------------------------------------------------
// Panel layout (boxels). The table background is pre-rendered at 2x into
// data/table.png; only live values are drawn here.

static const float kAccent[3] = {53 / 255.0f, 195 / 255.0f, 232 / 255.0f};
static const float kAmber[3] = {255 / 255.0f, 200 / 255.0f, 87 / 255.0f};
static const float kBg[3] = {14 / 255.0f, 22 / 255.0f, 33 / 255.0f};

struct Texture {
    unsigned int id = 0;
    int w = 0;
    int h = 0;
};

static XPLMWindowID gWindow = nullptr;
static XPLMFlightLoopID gFlightLoop = nullptr;
static XPLMMenuID gMenu = nullptr;
static XPLMMenuID gSubMenu = nullptr;
static int gMenuParentItem = -1;
static XPLMCommandRef gCommand = nullptr;
static XPLMCommandRef gSettingsCommand = nullptr;

static const int kMenuItemToggle = 0;
static const int kMenuItemSettings = 1;
static int gToggleItemTag = 1;
static int gSettingsItemTag = 2;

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
static float gTrack = 0.0f;
static bool gTrackValid = false;
static float gGroundSpeed = 0.0f;
static float gVerticalSpeed = 0.0f;
static double gPressureAltFt = 0.0;
static double gCockpitAltFt = 0.0;
static double gDisplayAltFt = 0.0;
static bool gAltUseCockpit = false;
static double gSelAltFt = 0.0;
static int gAutoPopupM = 0;
static int gTransAltM = 3000;
static int gTransLvlM = 3600;
static bool gAltSourceAuto = true;
static bool gSettingsOpen = false;
static int gInputFocus = 0;  // 0 = none, 1 = departure, 2 = arrival

struct AirportInfo {
    char icao[8] = "";
    bool found = false;
    int taFt = 0;
    int tlFt = 0;
};

static AirportInfo gDepAirport;
static AirportInfo gArrAirport;
static int gTransPhase = 0;  // 0 = climb/unknown, 1 = descent
static bool gAirborne = false;
static bool gStdPressure = true;

// Level-compliance result of the last update, used by the title-bar warning.
static bool gInBand = false;
static bool gHasUp = false;
static bool gHasDown = false;
static int gUpM = 0, gUpDiff = 0;
static int gDownM = 0, gDownDiff = 0;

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
static int gHiSelRow = 0;
static bool gHiSelOn = false;
static bool gHiDirty = true;
static bool gHiInit = false;

static Texture gTableTex;
static Texture gFontTex;
static Texture gSettingsTex;
static bool gTexturesTried = false;

static XPLMDataRef drLat = nullptr;
static XPLMDataRef drLon = nullptr;
static XPLMDataRef drHeading = nullptr;
static XPLMDataRef drTrack = nullptr;
static XPLMDataRef drGroundTrack = nullptr;
static XPLMDataRef drGroundSpeed = nullptr;
static XPLMDataRef drAlt = nullptr;
static XPLMDataRef drVerticalSpeed = nullptr;
static XPLMDataRef drCockpitAlt = nullptr;
static XPLMDataRef drStdPressure = nullptr;
static XPLMDataRef drSelAlt = nullptr;
static XPLMDataRef drSelAltHold = nullptr;
static XPLMDataRef drAgl = nullptr;
static XPLMDataRef drOnGround = nullptr;
static XPLMDataRef drPaused = nullptr;
static XPLMDataRef drElevation = nullptr;

static void logLine(const char* msg) {
    XPLMDebugString("[ChinaRVSM] ");
    XPLMDebugString(msg);
    XPLMDebugString("\n");
}

// X-Plane's macOS path APIs return HFS-style paths
// ("Macintosh HD:Users:name:X-Plane 12:"), not POSIX paths. CoreFoundation is
// the only reliable converter; simply replacing ':' would drop the volume.
static std::string posixPath(const char* path) {
    if (!path || !*path) return std::string();
#if APL
    if (!std::strchr(path, ':')) return std::string(path);
    CFStringRef in = CFStringCreateWithCString(kCFAllocatorDefault, path,
                                               kCFStringEncodingUTF8);
    if (!in) return std::string(path);
    CFURLRef url = CFURLCreateWithFileSystemPath(
        kCFAllocatorDefault, in, kCFURLHFSPathStyle, true);
    CFRelease(in);
    if (!url) return std::string(path);
    CFStringRef out = CFURLCopyFileSystemPath(url, kCFURLPOSIXPathStyle);
    CFRelease(url);
    if (!out) return std::string(path);
    char buffer[2048] = {0};
    const bool ok = CFStringGetFileSystemRepresentation(out, buffer,
                                                        sizeof(buffer));
    CFRelease(out);
    return ok ? std::string(buffer) : std::string(path);
#else
    return std::string(path);
#endif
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
    const Item items[3] = {
        {&gTableTex, "table", kTablePng, kTablePngSize},
        {&gFontTex, "ascii", kAsciiPng, kAsciiPngSize},
        {&gSettingsTex, "settings", kSettingsPng, kSettingsPngSize},
    };
    for (int i = 0; i < 3; ++i) {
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

static void buildHighlightPixels(int dir, int row, bool rowHighlight,
                                 int selRow, bool selHighlight) {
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
    if (selHighlight) {
        const int y = kTableTop + selRow * kRowH;
        hiFill(col + 1, y, kColW - 2, 1, 255, 200, 87, 230);
        hiFill(col + 1, y + kRowH - 1, kColW - 2, 1, 255, 200, 87, 150);
        hiFill(col + kColW - 3, y, 2, kRowH, 255, 200, 87, 210);
    }
    gHiDirty = true;
}

static void updateHighlight() {
    const bool hasAlt = gPressureAltFt > 0.0;
    const double meters = hasAlt ? gPressureAltFt * 0.3048 : 0.0;
    float course = gTrackValid ? gTrack : gHeading;
    if (!std::isfinite(course)) course = 0.0f;
    while (course < 0.0f) course += 360.0f;
    while (course >= 360.0f) course -= 360.0f;

    const int dir = (course >= 0.0f && course < 180.0f) ? 0 : 1;
    const RvsmLevel* levels = dir == 0 ? kEastLevels : kWestLevels;
    const int count = dir == 0 ? 22 : 23;

    int row = 0;
    bool rowHighlight = false;
    if (hasAlt) {
        double best = 1e9;
        for (int i = 0; i < count; ++i) {
            const double diff = std::fabs((double)levels[i].meters - meters);
            if (diff < best) { best = diff; row = i; }
        }
        rowHighlight = best <= 150.0;
    }

    gInBand = hasAlt && meters >= 8900.0 && meters <= 12500.0;
    gHasUp = gHasDown = false;
    gUpM = gDownM = gUpDiff = gDownDiff = 0;
    if (hasAlt) {
        for (int i = 0; i < count; ++i) {
            const int levelM = levels[i].meters;
            if ((double)levelM >= meters - 0.5 &&
                (!gHasUp || levelM < gUpM)) {
                gHasUp = true;
                gUpM = levelM;
                gUpDiff = (int)std::lround((double)levelM - meters);
                if (gUpDiff < 0) gUpDiff = 0;
            }
            if ((double)levelM <= meters + 0.5 &&
                (!gHasDown || levelM > gDownM)) {
                gHasDown = true;
                gDownM = levelM;
                gDownDiff = (int)std::lround(meters - (double)levelM);
                if (gDownDiff < 0) gDownDiff = 0;
            }
        }
    }

    int selRow = 0;
    bool selHighlight = false;
    if (gSelAltFt > 0.0) {
        const double selMeters = gSelAltFt * 0.3048;
        double best = 1e9;
        for (int i = 0; i < count; ++i) {
            const double diff = std::fabs((double)levels[i].meters - selMeters);
            if (diff < best) { best = diff; selRow = i; }
        }
        selHighlight = best <= 150.0;
    }

    if (gHiInit && dir == gHiDir && row == gHiRow &&
        rowHighlight == gHiRowOn && selRow == gHiSelRow &&
        selHighlight == gHiSelOn) {
        return;
    }
    buildHighlightPixels(dir, row, rowHighlight, selRow, selHighlight);
    gHiDir = dir;
    gHiRow = row;
    gHiRowOn = rowHighlight;
    gHiSelRow = selRow;
    gHiSelOn = selHighlight;
    gHiInit = true;

    char dbg[224];
    std::snprintf(dbg, sizeof(dbg),
                  "highlight dir=%d hdg=%.1f trk=%.1f altFt=%.1f "
                  "row=%d on=%d selFt=%.1f selRow=%d selOn=%d",
                  dir, (double)gHeading, (double)gTrack,
                  gPressureAltFt, row, rowHighlight ? 1 : 0,
                  gSelAltFt, selRow, selHighlight ? 1 : 0);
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
static void keyCallback(XPLMWindowID window, char inKey, XPLMKeyFlags inFlags,
                        char inVirtualKey, void* refcon, int losingFocus);

static void updateMenuCheck() {
    if (gSubMenu) {
        XPLMCheckMenuItem(gSubMenu, kMenuItemToggle,
                          gVisible ? xplm_Menu_Checked : xplm_Menu_Unchecked);
    }
}

static void setPanelVisible(bool visible) {
    if (!gWindow) return;
    gVisible = visible;
    if (!visible) {
        gSettingsOpen = false;
        if (gInputFocus) {
            gInputFocus = 0;
            XPLMTakeKeyboardFocus(nullptr);
        }
    }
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
    params.handleKeyFunc = keyCallback;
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

static void configPath(char* out, size_t size) {
    char prefs[1024] = {0};
    XPLMGetPrefsPath(prefs);
    std::string base = posixPath(prefs);
    const size_t slash = base.find_last_of("/\\");
    if (slash != std::string::npos) base.resize(slash + 1);
    else base.clear();
    std::snprintf(out, size, "%sChinaRVSM.cfg", base.c_str());
}

static bool readAptMeta(const char* path, const char* icao, int* outTaFt,
                        int* outTlFt) {
    FILE* f = std::fopen(path, "r");
    if (!f) {
        char log[1200];
        std::snprintf(log, sizeof(log), "cannot open %s (errno=%d)", path,
                      errno);
        logLine(log);
        return false;
    }

    char line[512];
    bool found = false;
    while (std::fgets(line, sizeof(line), f)) {
        char code[8] = {0};
        char region[4] = {0};
        char tlText[16] = {0};
        int elev = 0, mora = 0, taFt = 0;
        char type = 0, sep = 0;
        const int n = std::sscanf(
            line, "%7s %3s %*f %*f %d %c %d %c %d %15s",
            code, region, &elev, &type, &mora, &sep, &taFt, tlText);
        if (n != 8 || std::strncmp(code, icao, 4) != 0) continue;

        // TL is either an FL text ("FL118") or a plain foot value.
        int tlFt = 0;
        if (tlText[0] == 'F' && tlText[1] == 'L') {
            tlFt = std::atoi(tlText + 2) * 100;
        } else {
            tlFt = std::atoi(tlText);
        }
        if (taFt > 0 && tlFt > 0) {
            *outTaFt = taFt;
            *outTlFt = tlFt;
            found = true;
            break;
        }
    }
    std::fclose(f);
    return found;
}

// XPLMGetSystemPath is not always the X-System folder on macOS. The
// preferences path is always <root>/Output/preferences/<file>, so it gives a
// reliable root even when the legacy call returns something else.
static std::string xplaneRoot() {
    char prefs[1024] = {0};
    XPLMGetPrefsPath(prefs);
    std::string path = posixPath(prefs);
    const size_t marker = path.find("/Output/preferences/");
    if (marker != std::string::npos) {
        return path.substr(0, marker + 1);
    }
    char system[1024] = {0};
    XPLMGetSystemPath(system);
    std::string root = posixPath(system);
    if (!root.empty() && root.back() != '/' && root.back() != '\\') {
        root += '/';
    }
    return root;
}

// Reads the Navigraph/X-Plane airport metadata (TA/TL in feet). The user's
// Custom Data copy wins over the default copy shipped with X-Plane.
static bool lookupAirport(AirportInfo* airport, const char* role) {
    airport->found = false;
    airport->taFt = 0;
    airport->tlFt = 0;
    if (std::strlen(airport->icao) != 4) return false;

    const std::string base = xplaneRoot();

    const char* rel[] = {
        "Custom Data/earth_aptmeta.dat",
        "Resources/default data/earth_aptmeta.dat",
    };
    for (const char* r : rel) {
        const std::string path = base + r;
        if (readAptMeta(path.c_str(), airport->icao, &airport->taFt,
                        &airport->tlFt)) {
            airport->found = true;
            char log[224];
            std::snprintf(log, sizeof(log),
                          "%s airport %s TA=%d ft TL=%d ft (%s)", role,
                          airport->icao, airport->taFt, airport->tlFt, r);
            logLine(log);
            return true;
        }
    }

    char log[128];
    std::snprintf(log, sizeof(log), "%s airport %s not found, using defaults",
                  role, airport->icao);
    logLine(log);
    return false;
}

static void resolveAirports() {
    lookupAirport(&gDepAirport, "departure");
    lookupAirport(&gArrAirport, "arrival");
}

static void loadConfig() {
    char path[1200];
    configPath(path, sizeof(path));
    FILE* f = std::fopen(path, "r");
    if (!f) return;
    char line[256];
    char legacyDep[8] = "";
    while (std::fgets(line, sizeof(line), f)) {
        int value = 0;
        if (std::sscanf(line, "auto_popup_m=%d", &value) == 1) {
            gAutoPopupM = std::max(0, std::min(value, 12500));
            gAutoPopupM = (gAutoPopupM / 300) * 300;
        } else if (std::sscanf(line, "trans_alt_m=%d", &value) == 1) {
            gTransAltM = std::max(0, std::min(value, 12500));
            gTransAltM = (gTransAltM / 300) * 300;
        } else if (std::sscanf(line, "trans_lvl_m=%d", &value) == 1) {
            gTransLvlM = std::max(0, std::min(value, 15500));
            gTransLvlM = (gTransLvlM / 300) * 300;
        } else if (std::sscanf(line, "alt_source_auto=%d", &value) == 1) {
            gAltSourceAuto = value != 0;
        } else if (std::sscanf(line, "dep_icao=%7s", gDepAirport.icao) == 1) {
            for (char* p = gDepAirport.icao; *p; ++p) {
                *p = (char)std::toupper((unsigned char)*p);
            }
        } else if (std::sscanf(line, "arr_icao=%7s", gArrAirport.icao) == 1) {
            for (char* p = gArrAirport.icao; *p; ++p) {
                *p = (char)std::toupper((unsigned char)*p);
            }
        } else if (std::sscanf(line, "airport_icao=%7s", legacyDep) == 1) {
            for (char* p = legacyDep; *p; ++p) {
                *p = (char)std::toupper((unsigned char)*p);
            }
        }
    }
    std::fclose(f);
    if (!gDepAirport.icao[0] && legacyDep[0]) {
        std::snprintf(gDepAirport.icao, sizeof(gDepAirport.icao), "%s",
                      legacyDep);
    }
    if (gTransAltM > 0 && gTransLvlM > 0 &&
        gTransLvlM <= gTransAltM) {
        gTransLvlM = std::min(gTransAltM + 300, 15500);
    }
    resolveAirports();
}

static void saveConfig() {
    char path[1200];
    configPath(path, sizeof(path));
    FILE* f = std::fopen(path, "w");
    if (!f) {
        logLine("could not save settings");
        return;
    }
    std::fprintf(f, "auto_popup_m=%d\ntrans_alt_m=%d\ntrans_lvl_m=%d\n"
                    "alt_source_auto=%d\ndep_icao=%s\narr_icao=%s\n",
                 gAutoPopupM, gTransAltM, gTransLvlM,
                 gAltSourceAuto ? 1 : 0, gDepAirport.icao,
                 gArrAirport.icao);
    std::fclose(f);
}

static void adjustAutoPopup(int delta) {
    gAutoPopupM = std::max(0, std::min(gAutoPopupM + delta, 12500));
    gAutoPopupM = (gAutoPopupM / 300) * 300;
    saveConfig();
    char dbg[96];
    std::snprintf(dbg, sizeof(dbg), "auto popup threshold=%d m", gAutoPopupM);
    logLine(dbg);
}

static void adjustTransAlt(int delta) {
    if (gDepAirport.icao[0] || gArrAirport.icao[0]) {
        gDepAirport.icao[0] = '\0';
        gDepAirport.found = false;
        gArrAirport.icao[0] = '\0';
        gArrAirport.found = false;
        gInputFocus = 0;
        logLine("airport inputs cleared (manual TA/TL)");
    }
    gTransAltM = std::max(0, std::min(gTransAltM + delta, 12500));
    gTransAltM = (gTransAltM / 300) * 300;
    if (gTransAltM > 0 && gTransLvlM > 0 && gTransAltM >= gTransLvlM) {
        gTransLvlM = std::min(gTransAltM + 300, 15500);
    }
    saveConfig();
    char dbg[96];
    std::snprintf(dbg, sizeof(dbg), "transition TA=%d m TL=%d m",
                  gTransAltM, gTransLvlM);
    logLine(dbg);
}

static void adjustTransLvl(int delta) {
    if (gDepAirport.icao[0] || gArrAirport.icao[0]) {
        gDepAirport.icao[0] = '\0';
        gDepAirport.found = false;
        gArrAirport.icao[0] = '\0';
        gArrAirport.found = false;
        gInputFocus = 0;
        logLine("airport inputs cleared (manual TA/TL)");
    }
    gTransLvlM = std::max(0, std::min(gTransLvlM + delta, 15500));
    gTransLvlM = (gTransLvlM / 300) * 300;
    if (gTransLvlM > 0 && gTransAltM > 0 &&
        gTransLvlM <= gTransAltM) {
        gTransLvlM = std::min(gTransAltM + 300, 15500);
    }
    saveConfig();
    char dbg[96];
    std::snprintf(dbg, sizeof(dbg), "transition TA=%d m TL=%d m",
                  gTransAltM, gTransLvlM);
    logLine(dbg);
}

static void toggleAltSourceAuto() {
    gAltSourceAuto = !gAltSourceAuto;
    saveConfig();
    logLine(gAltSourceAuto ? "altitude auto switch=on"
                           : "altitude auto switch=off");
}

static void setSettingsOpen(bool open) {
    if (open && !gVisible) {
        setPanelVisible(true);
        rvsmOnUserShow(gAuto);
    }
    gSettingsOpen = open;
    if (!open && gInputFocus) {
        gInputFocus = 0;
        XPLMTakeKeyboardFocus(nullptr);
    }
}

// ---------------------------------------------------------------------------
// Drawing

static void drawPanelTexture(const Texture& tex) {
    if (!tex.id) return;
    const float x0 = gOffX;
    const float x1 = gOffX + (float)kUiW * gScale;
    const float yTop = gWinH - gOffY;
    const float yBot = gWinH - (gOffY + (float)kUiH * gScale);
    XPLMSetGraphicsState(0, 1, 0, 0, 1, 0, 0);
    XPLMBindTexture2d((int)tex.id, 0);
    glEnable(GL_TEXTURE_2D);
    glColor4f(1, 1, 1, 1);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glBegin(GL_QUADS);
    glTexCoord2f(0, 0); glVertex2f(x0, yTop);
    glTexCoord2f(1, 0); glVertex2f(x1, yTop);
    glTexCoord2f(1, 1); glVertex2f(x1, yBot);
    glTexCoord2f(0, 1); glVertex2f(x0, yBot);
    glEnd();
    glDisable(GL_TEXTURE_2D);
}

static void drawOverlay() {
    if (!gVisible) return;

    if (gSettingsOpen) {
        drawPanelTexture(gSettingsTex);
        char val[32];
        std::snprintf(val, sizeof(val), "%d m", gAutoPopupM);
        const float vw = textWidth(val, 24.0f);
        text((float)kUiW * 0.5f - vw * 0.5f, 268.0f, 24.0f,
             1.0f, 1.0f, 1.0f, 1.0f, val);

        std::snprintf(val, sizeof(val), "%d m", gTransAltM);
        text(380.0f - textWidth(val, 12.0f) * 0.5f, 348.0f, 12.0f,
             1.0f, 1.0f, 1.0f, 1.0f, val);
        std::snprintf(val, sizeof(val), "%d m", gTransLvlM);
        text(380.0f - textWidth(val, 12.0f) * 0.5f, 405.0f, 12.0f,
             1.0f, 1.0f, 1.0f, 1.0f, val);

        text(300.0f, 438.0f, 11.0f,
             gAltSourceAuto ? kAccent[0] : 0.5f,
             gAltSourceAuto ? kAccent[1] : 0.58f,
             gAltSourceAuto ? kAccent[2] : 0.66f, 1.0f,
             gAltSourceAuto ? "[x]" : "[ ]");

        auto drawAirport = [&](const AirportInfo& airport, int focusId,
                               float inputCy, float resultCy) {
            char code[8] = "----";
            if (airport.icao[0]) {
                std::snprintf(code, sizeof(code), "%s", airport.icao);
            }
            const float cw = textWidth(code, 13.0f);
            const bool focused = gInputFocus == focusId;
            const float cr = airport.icao[0] ? 1.0f : 0.45f;
            const float cg = airport.icao[0] ? 1.0f : 0.55f;
            const float cb = airport.icao[0] ? 1.0f : 0.65f;
            text(380.0f - cw * 0.5f, inputCy, 13.0f, cr, cg, cb, 1.0f, code);
            if (focused) {
                text(380.0f + cw * 0.5f + 2.0f, inputCy, 13.0f, kAccent[0],
                     kAccent[1], kAccent[2], 1.0f, "|");
            }

            if (airport.found) {
                std::snprintf(val, sizeof(val), "TA %d  TL %d FT",
                              airport.taFt, airport.tlFt);
                text(380.0f - textWidth(val, 8.5f) * 0.5f, resultCy, 8.5f,
                     kAccent[0], kAccent[1], kAccent[2], 1.0f, val);
            } else {
                const char* msg = airport.icao[0] ? "NOT FOUND - DEFAULT"
                                                  : "NOT SET - DEFAULT";
                text(380.0f - textWidth(msg, 8.5f) * 0.5f, resultCy, 8.5f,
                     0.62f, 0.72f, 0.78f, 1.0f, msg);
            }
        };
        drawAirport(gDepAirport, 1, 488.0f, 516.0f);
        drawAirport(gArrAirport, 2, 540.0f, 568.0f);
        return;
    }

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

    // Level-compliance warning in the spare title-bar space.
    if (gPressureAltFt > 0.0 && !gHiRowOn) {
        char warn[160];
        const long meters = std::lround(gPressureAltFt * 0.3048);
        if (gInBand) {
            int n = std::snprintf(warn, sizeof(warn), "! NOT %s %ldm",
                                  dir == 0 ? "EAST" : "WEST", meters);
            if (gHasUp && n > 0 && n < (int)sizeof(warn)) {
                n += std::snprintf(warn + n, sizeof(warn) - (size_t)n,
                                   " UP%d+%d", gUpM, gUpDiff);
            }
            if (gHasDown && n > 0 && n < (int)sizeof(warn)) {
                std::snprintf(warn + n, sizeof(warn) - (size_t)n,
                              " DN%d-%d", gDownM, gDownDiff);
            }
        } else {
            std::snprintf(warn, sizeof(warn),
                          "OUTSIDE RVSM 8900-12500m");
        }
        text(300.0f, 18.0f, 9.0f,
             gInBand ? kAmber[0] : 0.62f,
             gInBand ? kAmber[1] : 0.72f,
             gInBand ? kAmber[2] : 0.78f, 1.0f, warn);
    }

    char buf[64];
    int hdg = (int)std::lround(gHeading) % 360;
    if (hdg < 0) hdg += 360;
    std::snprintf(buf, sizeof(buf), "%03d\u00b0", hdg);
    text(82.0f, 74.0f, 12.5f,
         gHiRowOn ? kAccent[0] : 1.0f,
         gHiRowOn ? kAccent[1] : 1.0f,
         gHiRowOn ? kAccent[2] : 1.0f, 1.0f, buf);

    int trk = (int)std::lround(gTrack) % 360;
    if (trk < 0) trk += 360;
    if (gTrackValid) {
        std::snprintf(buf, sizeof(buf), "%03d\u00b0", trk);
        text(192.0f, 74.0f, 12.5f, kAccent[0], kAccent[1], kAccent[2],
             1.0f, buf);
    } else {
        text(192.0f, 74.0f, 12.5f, 0.62f, 0.72f, 0.78f, 1.0f, "--");
    }

    const long altM = std::lround(gDisplayAltFt * 0.3048 / 10.0) * 10;
    const long altFt = std::lround(gDisplayAltFt / 10.0) * 10;
    std::snprintf(buf, sizeof(buf), "%ld m / %ld ft", altM, altFt);
    text(300.0f, 74.0f, 12.5f, 1, 1, 1, 1, buf);
    text(448.0f, 74.0f, 8.5f,
         gAltUseCockpit ? kAmber[0] : 0.62f,
         gAltUseCockpit ? kAmber[1] : 0.72f,
         gAltUseCockpit ? kAmber[2] : 0.78f, 1.0f,
         gAltUseCockpit ? "[QNH]" : "[STD]");

    text(532.0f, 74.0f, 11.5f, 0.90f, 0.95f, 1.0f, 1.0f,
         dir == 0 ? "000\u00b0-179\u00b0" : "180\u00b0-359\u00b0");

    if (gSelAltFt > 0.0) {
        const long selFt = std::lround(gSelAltFt / 10.0) * 10;
        std::snprintf(buf, sizeof(buf), "SEL %ld ft", selFt);
        text(400.0f, 660.0f, 9.0f, kAmber[0], kAmber[1], kAmber[2],
             1.0f, buf);
    }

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

    if (gSettingsOpen) {
        if (status == xplm_MouseDown) {
            // The main close button stays available above the settings card.
            if (nearButton((float)(kUiW - 25), 18.0f, 16.0f)) {
                setPanelVisible(false);
                rvsmOnUserHide(gAuto);
                return 1;
            }
            if (ux >= 300.0f && ux <= 460.0f &&
                uy >= 474.0f && uy <= 502.0f) {
                gInputFocus = 1;
                XPLMTakeKeyboardFocus(gWindow);
                logLine("departure airport input focused");
                return 1;
            }
            if (ux >= 300.0f && ux <= 460.0f &&
                uy >= 526.0f && uy <= 554.0f) {
                gInputFocus = 2;
                XPLMTakeKeyboardFocus(gWindow);
                logLine("arrival airport input focused");
                return 1;
            }
            if (gInputFocus) {
                gInputFocus = 0;
                XPLMTakeKeyboardFocus(nullptr);
            }
            if (nearButton(666.0f, 18.0f, 14.0f) ||
                nearButton(586.0f, 185.0f, 16.0f) ||
                (ux >= 290.0f && ux <= 470.0f &&
                 uy >= 592.0f && uy <= 640.0f) ||
                ux < 150.0f || ux > 610.0f ||
                uy < 150.0f || uy > 670.0f) {
                setSettingsOpen(false);
                return 1;
            }
            if (nearButton(250.0f, 268.0f, 26.0f)) {
                adjustAutoPopup(-300);
                return 1;
            }
            if (nearButton(510.0f, 268.0f, 26.0f)) {
                adjustAutoPopup(300);
                return 1;
            }
            if (nearButton(300.0f, 348.0f, 18.0f)) {
                adjustTransAlt(-300);
                return 1;
            }
            if (nearButton(460.0f, 348.0f, 18.0f)) {
                adjustTransAlt(300);
                return 1;
            }
            if (nearButton(300.0f, 405.0f, 18.0f)) {
                adjustTransLvl(-300);
                return 1;
            }
            if (nearButton(460.0f, 405.0f, 18.0f)) {
                adjustTransLvl(300);
                return 1;
            }
            if (ux >= 290.0f && ux <= 500.0f &&
                uy >= 425.0f && uy <= 452.0f) {
                toggleAltSourceAuto();
                return 1;
            }
        }
        return inPanel ? 1 : 0;
    }

    if (status == xplm_MouseDown &&
        nearButton((float)kUiW - 94.0f, 18.0f, 13.0f)) {
        setSettingsOpen(true);
        return 1;
    }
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

    // Click the [STD]/[QNH] source marker to switch the displayed altitude.
    if (status == xplm_MouseDown && nearButton(444.0f, 74.0f, 24.0f)) {
        gAltUseCockpit = !gAltUseCockpit;
        if (gAltSourceAuto) {
            gAltSourceAuto = false;
            saveConfig();
        }
        logLine(gAltUseCockpit ? "altitude source=QNH (manual)"
                               : "altitude source=STD (manual)");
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

static AirportInfo* focusedAirport() {
    if (gInputFocus == 1) return &gDepAirport;
    if (gInputFocus == 2) return &gArrAirport;
    return nullptr;
}

static void updateAirportLookup(AirportInfo* airport, const char* role) {
    if (std::strlen(airport->icao) == 4) {
        lookupAirport(airport, role);
    } else {
        airport->found = false;
        airport->taFt = 0;
        airport->tlFt = 0;
    }
    saveConfig();
}

static void keyCallback(XPLMWindowID, char inKey, XPLMKeyFlags inFlags,
                        char, void*, int losingFocus) {
    if (losingFocus) {
        gInputFocus = 0;
        return;
    }
    AirportInfo* airport = focusedAirport();
    if (!gVisible || !gSettingsOpen || !airport) return;
    if (inFlags & xplm_UpFlag) return;
    const char* role = (gInputFocus == 1) ? "departure" : "arrival";

    if (inKey == 27) {  // Escape: release the keyboard without clearing text.
        gInputFocus = 0;
        XPLMTakeKeyboardFocus(nullptr);
        logLine("airport input focus released");
        return;
    }
    if (inKey == 8 || inKey == 127) {  // Backspace / delete
        const size_t len = std::strlen(airport->icao);
        if (len > 0) airport->icao[len - 1] = '\0';
        updateAirportLookup(airport, role);
        return;
    }
    if (inKey == 13 || inKey == 10) {  // Enter commits the current value.
        updateAirportLookup(airport, role);
        return;
    }

    const char c = (char)std::toupper((unsigned char)inKey);
    if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))) return;
    const size_t len = std::strlen(airport->icao);
    if (len >= 4) return;
    airport->icao[len] = c;
    airport->icao[len + 1] = '\0';
    char log[128];
    std::snprintf(log, sizeof(log), "%s airport input=%s", role,
                  airport->icao);
    logLine(log);
    if (len + 1 == 4) updateAirportLookup(airport, role);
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
    if (drGroundSpeed) gGroundSpeed = XPLMGetDataf(drGroundSpeed);

    gTrackValid = false;
    float track = 0.0f;
    if (drTrack) track = XPLMGetDataf(drTrack);
    if (std::isfinite(track) && gGroundSpeed > 5.0f) {
        gTrack = track;
        gTrackValid = true;
    } else if (drGroundTrack) {
        const float fallback = XPLMGetDataf(drGroundTrack);
        if (std::isfinite(fallback) && gGroundSpeed > 5.0f) {
            gTrack = fallback;
            gTrackValid = true;
        }
    }
    if (!gTrackValid) gTrack = gHeading;

    if (drAlt) gPressureAltFt = XPLMGetDatad(drAlt);
    if (drCockpitAlt) gCockpitAltFt = XPLMGetDataf(drCockpitAlt);
    else gCockpitAltFt = 0.0;
    if (drVerticalSpeed) gVerticalSpeed = XPLMGetDataf(drVerticalSpeed);

    // Climb uses the departure airport's TA; descent uses the arrival
    // airport's TL. A level segment keeps the phase from the last trend.
    if (gVerticalSpeed > 200.0f) gTransPhase = 0;
    else if (gVerticalSpeed < -200.0f) gTransPhase = 1;

    const bool hasDep = gDepAirport.found && gDepAirport.taFt > 0;
    const bool hasArr = gArrAirport.found && gArrAirport.tlFt > 0;
    const double meters = gPressureAltFt * 0.3048;
    if (gAltSourceAuto) {
        if (hasDep || hasArr) {
            if (gTransPhase == 0) {
                const double taM = hasDep
                                       ? (double)gDepAirport.taFt * 0.3048
                                       : (double)gTransAltM;
                if (taM > 0.0) gAltUseCockpit = meters < taM;
            } else {
                const double tlM = hasArr
                                       ? (double)gArrAirport.tlFt * 0.3048
                                       : (double)gTransLvlM;
                if (tlM > 0.0) gAltUseCockpit = meters < tlM;
            }
        } else if (gTransLvlM > 0 && gTransLvlM > gTransAltM) {
            if (meters >= gTransLvlM) {
                gAltUseCockpit = false;   // STD at/above the transition level
            } else if (meters < gTransAltM) {
                gAltUseCockpit = true;    // QNH below the transition altitude
            }
            // Inside the transition layer the last source is kept.
        }
    }

    gDisplayAltFt = (gAltUseCockpit && gCockpitAltFt > 0.0)
                        ? gCockpitAltFt
                        : gPressureAltFt;
    if (drStdPressure) gStdPressure = XPLMGetDatai(drStdPressure) != 0;

    gSelAltFt = 0.0;
    if (drSelAlt) {
        const float dial = XPLMGetDataf(drSelAlt);
        if (dial > 0.0f) gSelAltFt = dial;
    }
    if (gSelAltFt <= 0.0 && drSelAltHold) {
        const float hold = XPLMGetDataf(drSelAltHold);
        if (hold > 0.0f) gSelAltFt = hold;
    }

    bool onGround = true;
    if (drOnGround) {
        onGround = XPLMGetDatai(drOnGround) != 0;
    } else if (drElevation) {
        onGround = XPLMGetDatad(drElevation) < 30.0;
    }
    float agl = 0.0f;
    if (drAgl) agl = XPLMGetDataf(drAgl);
    gAirborne = !onGround && agl > 12.0f;

    // Auto-popup threshold: 0 means any airborne altitude. While the settings
    // card is open the auto state is left alone, so changing the threshold
    // cannot yank the panel out from under the user.
    if (!gSettingsOpen) {
        const double meters = gPressureAltFt * 0.3048;
        const bool abovePopup =
            gAutoPopupM <= 0 || meters >= (double)gAutoPopupM;
        const RvsmAutoAction action =
            rvsmUpdateAuto(gAuto, gFir != nullptr, gAirborne && abovePopup);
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

static void menuHandler(void*, void* itemRef) {
    if (itemRef == &gToggleItemTag) {
        toggleUser();
    } else if (itemRef == &gSettingsItemTag) {
        setSettingsOpen(true);
    }
}

static int settingsCommandHandler(XPLMCommandRef, XPLMCommandPhase phase,
                                  void*) {
    if (phase == xplm_CommandBegin) setSettingsOpen(true);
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

    {
        char sys[1024] = {0};
        char prefs[1024] = {0};
        XPLMGetSystemPath(sys);
        XPLMGetPrefsPath(prefs);
        char log[2200];
        const std::string sysPosix = posixPath(sys);
        const std::string prefsPosix = posixPath(prefs);
        std::snprintf(log, sizeof(log), "system path=[%s] prefs=[%s]",
                      sysPosix.c_str(), prefsPosix.c_str());
        logLine(log);
    }

    drLat = XPLMFindDataRef("sim/flightmodel/position/latitude");
    drLon = XPLMFindDataRef("sim/flightmodel/position/longitude");
    drHeading = XPLMFindDataRef("sim/flightmodel/position/true_psi");
    drTrack = XPLMFindDataRef("sim/flightmodel/position/hpath");
    drGroundTrack = XPLMFindDataRef(
        "sim/cockpit2/gauges/indicators/ground_track_true_pilot");
    drGroundSpeed = XPLMFindDataRef("sim/flightmodel/position/groundspeed");
    drAlt = XPLMFindDataRef("sim/flightmodel2/position/pressure_altitude");
    drVerticalSpeed =
        XPLMFindDataRef("sim/flightmodel/position/vh_ind_fpm");
    drCockpitAlt =
        XPLMFindDataRef("sim/cockpit2/gauges/indicators/altitude_ft_pilot");
    drStdPressure = XPLMFindDataRef(
        "sim/cockpit2/gauges/actuators/barometer_setting_is_std_pilot");
    drSelAlt = XPLMFindDataRef("sim/cockpit2/autopilot/altitude_dial_ft");
    drSelAltHold = XPLMFindDataRef("sim/cockpit2/autopilot/altitude_hold_ft");
    drAgl = XPLMFindDataRef("sim/flightmodel/position/y_agl");
    drOnGround = XPLMFindDataRef("sim/flightmodel/failures/onground_any");
    drPaused = XPLMFindDataRef("sim/time/paused");
    drElevation = XPLMFindDataRef("sim/flightmodel/position/elevation");

    if (!drLat || !drLon || !drAlt) {
        logLine("required datarefs missing");
        return 0;
    }

    loadConfig();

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

    gSettingsCommand = XPLMCreateCommand(
        "ChinaRVSM/settings", "Open the China RVSM auto-popup settings");
    if (gSettingsCommand) {
        XPLMRegisterCommandHandler(gSettingsCommand, settingsCommandHandler, 1,
                                   nullptr);
    }

    gMenu = XPLMFindPluginsMenu();
    if (gMenu) {
        // One row in the Plugins menu; hovering opens the submenu.
        gMenuParentItem = XPLMAppendMenuItem(
            gMenu, "\u4e2d\u56fd RVSM", nullptr, 0);
        if (gMenuParentItem >= 0) {
            gSubMenu = XPLMCreateMenu(
                "\u4e2d\u56fd RVSM", gMenu, gMenuParentItem,
                menuHandler, nullptr);
        }
        if (gSubMenu) {
            XPLMAppendMenuItem(gSubMenu, "\u663e\u793a/\u9690\u85cf\u9ad8\u5ea6\u5c42\u8868",
                               &gToggleItemTag, 0);
            XPLMAppendMenuItem(gSubMenu, "\u8fc7\u6e21\u9ad8\u5ea6\u4e0e\u81ea\u52a8\u5f39\u51fa\u8bbe\u7f6e\u2026",
                               &gSettingsItemTag, 0);
            updateMenuCheck();
        } else {
            logLine("could not create plugin submenu");
        }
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
    if (gSettingsCommand) {
        XPLMUnregisterCommandHandler(gSettingsCommand, settingsCommandHandler,
                                     1, nullptr);
        gSettingsCommand = nullptr;
    }
    if (gSubMenu) {
        XPLMDestroyMenu(gSubMenu);
        gSubMenu = nullptr;
    }
    if (gMenu && gMenuParentItem >= 0) {
        XPLMRemoveMenuItem(gMenu, gMenuParentItem);
        gMenuParentItem = -1;
    }
    if (gWindow) {
        XPLMDestroyWindow(gWindow);
        gWindow = nullptr;
    }
    gTableTex.id = 0;
    gFontTex.id = 0;
    gSettingsTex.id = 0;
    logLine("stopped");
}

PLUGIN_API void XPluginEnable(void) {}
PLUGIN_API void XPluginDisable(void) {}

PLUGIN_API void XPluginReceiveMessage(XPLMPluginID, int, void*) {}
