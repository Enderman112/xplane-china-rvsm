#pragma once

// Pure auto-show state machine, kept free of X-Plane dependencies so it can be
// unit tested on the command line.
struct RvsmAutoState {
    bool active = false;      // inside a Chinese FIR and airborne
    bool autoShown = false;   // panel was opened automatically
    bool suppressed = false;  // user hid an auto-opened panel for this entry
    bool initialized = false;
};

struct RvsmAutoAction {
    bool show = false;
    bool hide = false;
};

// Call once per update tick. inChina is the FIR test, airborne is the
// "actually flying" test.
inline RvsmAutoAction rvsmUpdateAuto(RvsmAutoState& s, bool inChina, bool airborne) {
    RvsmAutoAction a;
    const bool active = inChina && airborne;
    if (!s.initialized) {
        s.initialized = true;
        s.active = false;
    }
    if (active && !s.active && !s.suppressed) {
        s.autoShown = true;
        a.show = true;
    }
    if (!active && s.active) {
        if (s.autoShown) a.hide = true;
        s.autoShown = false;
    }
    if (!active) s.suppressed = false;
    s.active = active;
    return a;
}

inline void rvsmOnUserShow(RvsmAutoState& s) {
    s.autoShown = false;
    s.suppressed = false;
}

inline void rvsmOnUserHide(RvsmAutoState& s) {
    s.autoShown = false;
    if (s.active) s.suppressed = true;
}
