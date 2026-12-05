#pragma once

#include "HRTFData.h"
#include <vector>
#include <cmath>
#include <climits>

//==============================================================================
// Looks up the nearest measured HRTF for a requested azimuth / elevation and
// returns the two ear FIRs. Azimuth convention matches the plugin parameter:
// positive = source to the LEFT, 0 = front (kept from Milestone 1).
//==============================================================================
class HRTFDatabase
{
public:
    void prepare()
    {
        rows.clear();
        for (int i = 0; i < hrtf::kNumPoints; ++i)
        {
            const auto& p = hrtf::kPoints[i];
            Row* row = nullptr;
            for (auto& r : rows)
                if (r.elevation == p.elevation) { row = &r; break; }

            if (row == nullptr)
            {
                rows.push_back ({ p.elevation, {} });
                row = &rows.back();
            }
            row->entries.push_back ({ p.azimuth, p.offset });
        }
        built = ! rows.empty();
    }

    void getFilters (float azParam, float elevDeg,
                     const float*& leftEar, const float*& rightEar, int& taps) const
    {
        taps = hrtf::kNumTaps;
        if (! built) { leftEar = rightEar = nullptr; return; }

        const bool sourceLeft = azParam > 0.0f;

        // Fold absolute azimuth into the measured 0..180 range.
        float a = std::fabs (azParam);
        while (a > 360.0f) a -= 360.0f;
        if (a > 180.0f) a = 360.0f - a;

        const int elevTarget = (int) std::lround (elevDeg);
        const int azTarget    = (int) std::lround (a);

        const Row* bestRow = &rows[0];
        int bestDe = INT_MAX;
        for (auto& r : rows)
        {
            const int d = std::abs (r.elevation - elevTarget);
            if (d < bestDe) { bestDe = d; bestRow = &r; }
        }

        int bestOff = bestRow->entries[0].offset;
        int bestDa  = INT_MAX;
        for (auto& e : bestRow->entries)
        {
            const int d = std::abs (e.azimuth - azTarget);
            if (d < bestDa) { bestDa = d; bestOff = e.offset; }
        }

        const float* L = &hrtf::kLeft [bestOff];
        const float* R = &hrtf::kRight[bestOff];

        // Right hemisphere: use directly. Left hemisphere: swap the two ears.
        if (sourceLeft) { leftEar = R; rightEar = L; }
        else            { leftEar = L; rightEar = R; }
    }

private:
    struct Entry { int azimuth; int offset; };
    struct Row   { int elevation; std::vector<Entry> entries; };

    std::vector<Row> rows;
    bool built = false;
};
