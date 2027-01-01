#pragma once

// The cars' measured g-g-v tables the computer drivers plan on (lc-ai's `GgvTable`, `ggv_tables.rs` for V3's
// and `ggv_tables_v4.rs` for V4's): steady cornering, braking (with the computer's ABS) and traction (with
// its TC) against speed on level ground. Written by tools/v4-ggv-gen.py into ggv_tables.cpp.
#include <span>
#include <string_view>
#include <vector>

namespace lcd::v4 {

struct GgvTable {
    std::span<const double> speedsMs;
    std::span<const double> latG;
    std::span<const double> brakeG;
    std::span<const double> accelG;
    /// Share of the extra grip a compression gives (crests always cost the whole loss)
    double compressionGain = 1.0;
    /// The road wheels' lock (deg) and the wheelbase (m) of the table's full-lock curvature
    double lockRoadDeg = 0.0;
    double wheelbaseM = 0.0;
};

/// A table of the world's own making (a car with none of its own, measured or given): keeps its numbers
struct OwnGgvTable {
    std::vector<double> speeds, lat, brake, accel;
    GgvTable table;
};

/// V3's table of a model (`ggv_table`, `has_ggv_table`); none for a car without one
const GgvTable* ggvTableV3(std::string_view modelId);
/// V4's, where one was measured
const GgvTable* ggvTableV4(std::string_view modelId);
/// `GGV_TABLES[id] ?? GGV_TABLES['f12026-car']`
const GgvTable& ggvTableOrDefault(std::string_view modelId);

} // namespace lcd::v4
