#include "airspace.h"
#include "airspace_data.h"

static bool pointInPolygon(const float* pts, int count, double lat, double lon) {
    bool inside = false;
    for (int i = 0, j = count - 1; i < count; j = i++) {
        const double xi = pts[i * 2], yi = pts[i * 2 + 1];
        const double xj = pts[j * 2], yj = pts[j * 2 + 1];
        if (((yi > lat) != (yj > lat)) &&
            (lon < (xj - xi) * (lat - yi) / (yj - yi) + xi)) {
            inside = !inside;
        }
    }
    return inside;
}

const FirInfo* rvsmFindFir(double latitude, double longitude) {
    if (latitude < 3.0 || latitude > 54.0 || longitude < 72.0 || longitude > 136.0) {
        return nullptr;
    }
    for (int f = 0; f < (int)(sizeof(kFirs) / sizeof(kFirs[0])); ++f) {
        if (pointInPolygon(&kFirPoints[kFirs[f].first][0], kFirs[f].count,
                           latitude, longitude)) {
            static FirInfo info;
            info.code = kFirs[f].code;
            info.name = kFirs[f].name;
            return &info;
        }
    }
    return nullptr;
}
