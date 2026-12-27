#pragma once

#include "sim/drive_state.hpp"

namespace lcd {

/// What a drive did to a tyre's tread, as far as it shows; 0 to 1 each
struct TyreLook {
    double worn = 0.0;
    double hot = 0.0;
    double grained = 0.0;
    double blistered = 0.0;
    /// Dirt and rubber from beside the line
    double pickedUp = 0.0;
};

/// As the web's src/lib/render/tyre-look.ts, tyreLooksFromTelemetry
TyreLook tyreLookOf(const TyreReading& tyre);

} // namespace lcd
