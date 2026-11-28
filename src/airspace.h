#pragma once

struct FirInfo {
    const char* code;
    const char* name;
};

// Returns the FIR containing the given position, or nullptr when outside all
// nine mainland Chinese FIRs (Hong Kong and Taipei FIRs are intentionally
// excluded because they use feet-based level allocation).
const FirInfo* rvsmFindFir(double latitude, double longitude);
