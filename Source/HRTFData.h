#pragma once

// Interface to the auto-generated KEMAR HRTF tables (defined in the generated
// HRTFData.cpp produced at build time by tools/gen_hrtf.py).
namespace hrtf
{
    struct Point
    {
        int elevation;   // degrees, -40..90
        int azimuth;     // degrees, 0..180 (right hemisphere)
        int offset;      // start index into kLeft / kRight (in floats)
    };

    extern const int   kNumTaps;      // 128
    extern const int   kNumPoints;    // number of measured positions
    extern const Point kPoints[];     // sorted by elevation, then azimuth
    extern const float kLeft[];       // left-ear FIRs,  kNumPoints * kNumTaps
    extern const float kRight[];      // right-ear FIRs, kNumPoints * kNumTaps
}
