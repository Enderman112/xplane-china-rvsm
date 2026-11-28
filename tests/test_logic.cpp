#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "airspace.h"
#include "state.h"

static int failures = 0;

static void expectFir(const char* what, double lat, double lon, const char* want) {
    const FirInfo* f = rvsmFindFir(lat, lon);
    const char* got = f ? f->code : "(outside)";
    if (std::strcmp(got, want) != 0) {
        std::printf("FAIL %-28s %.3f,%.3f -> %s (want %s)\n", what, lat, lon, got, want);
        ++failures;
    } else {
        std::printf("ok   %-28s %.3f,%.3f -> %s\n", what, lat, lon, got);
    }
}

int main() {
    expectFir("Beijing", 40.08, 116.58, "ZBPE");
    expectFir("Shanghai", 31.20, 121.50, "ZSHA");
    expectFir("Guangzhou", 23.12, 113.30, "ZGZU");
    expectFir("Urumqi", 43.90, 87.60, "ZWUQ");
    expectFir("Kunming", 25.00, 102.70, "ZPKM");
    expectFir("Harbin", 45.80, 126.60, "ZYSH");
    expectFir("Sanya", 18.30, 109.50, "ZJSA");
    expectFir("Lhasa", 29.65, 91.10, "ZPKM");
    expectFir("Wuhan", 30.60, 114.30, "ZHWH");
    expectFir("Hohhot", 40.85, 111.75, "ZBPE");
    expectFir("Nanning", 22.80, 108.35, "ZGZU");
    expectFir("Kashgar", 39.47, 75.98, "ZWUQ");
    expectFir("Hainan south", 17.00, 110.50, "ZJSA");
    expectFir("Bohai", 38.50, 120.00, "ZYSH");
    expectFir("East China Sea", 31.00, 123.50, "ZSHA");
    expectFir("Yellow Sea", 37.00, 123.00, "ZSHA");

    // These are deliberately outside the nine mainland FIRs.
    expectFir("Hong Kong", 22.30, 114.17, "(outside)");
    expectFir("Taipei", 25.08, 121.55, "(outside)");
    expectFir("Seoul", 37.55, 126.99, "(outside)");
    expectFir("Tokyo", 35.68, 139.69, "(outside)");
    expectFir("Hanoi", 21.03, 105.85, "(outside)");
    expectFir("Ulaanbaatar", 47.89, 106.91, "(outside)");
    expectFir("Vladivostok", 43.12, 131.89, "(outside)");
    expectFir("Manila", 14.60, 120.98, "(outside)");
    expectFir("Singapore", 1.35, 103.82, "(outside)");

    std::printf("\n-- auto state machine --\n");
    {
        RvsmAutoState s;
        RvsmAutoAction a = rvsmUpdateAuto(s, false, true);
        assert(!a.show && !a.hide);
        a = rvsmUpdateAuto(s, true, true);
        if (!a.show) { std::printf("FAIL initial entry does not show\n"); ++failures; }
        if (!s.autoShown) { std::printf("FAIL mark autoShown\n"); ++failures; }
        a = rvsmUpdateAuto(s, true, true);
        if (a.show) { std::printf("FAIL repeat show\n"); ++failures; }
        rvsmOnUserHide(s);
        a = rvsmUpdateAuto(s, true, true);
        if (a.show) { std::printf("FAIL show after user hide\n"); ++failures; }
        a = rvsmUpdateAuto(s, false, false);
        if (a.hide) { std::printf("FAIL hide after user hide\n"); ++failures; }
        a = rvsmUpdateAuto(s, true, true);
        if (!a.show) { std::printf("FAIL re-entry after user hide\n"); ++failures; }
    }
    {
        RvsmAutoState s;
        RvsmAutoAction a = rvsmUpdateAuto(s, true, true);
        if (!a.show) { std::printf("FAIL auto show\n"); ++failures; }
        a = rvsmUpdateAuto(s, false, false);
        if (!a.hide) { std::printf("FAIL auto hide when leaving FIR\n"); ++failures; }
        a = rvsmUpdateAuto(s, true, true);
        if (!a.show) { std::printf("FAIL re-entry auto show\n"); ++failures; }
    }
    {
        RvsmAutoState s;
        rvsmOnUserShow(s);  // panel opened manually while outside
        RvsmAutoAction a = rvsmUpdateAuto(s, false, true);
        if (a.show || a.hide) { std::printf("FAIL manual panel outside\n"); ++failures; }
        a = rvsmUpdateAuto(s, true, true);
        if (!a.show) { std::printf("FAIL entry with manual panel\n"); ++failures; }
        s.autoShown = false;  // plugin does this when the panel is already open
        a = rvsmUpdateAuto(s, false, false);
        if (a.hide) { std::printf("FAIL manual panel hidden on exit\n"); ++failures; }
    }
    {
        RvsmAutoState s;
        rvsmUpdateAuto(s, true, false);  // on the ground inside a FIR
        if (s.active) { std::printf("FAIL on-ground marked active\n"); ++failures; }
    }

    std::printf(failures ? "\n%d FAILURE(S)\n" : "\nall logic tests passed\n", failures);
    return failures ? 1 : 0;
}
