#pragma once

namespace lcd {

// What the player can have more of the faster the car goes (the web's render/camera-feel.ts): a wider view,
// darker corners, a blur away from the middle, and more shake. All of it is on top of what a view does by
// itself.

/// Shares of the most there is, 0 to 1, as the settings have them (`cameraFeel`)
struct CameraFeel {
    double widening = 0.0;
    double darkening = 0.0;
    double blur = 0.0;
    double shake = 0.0;
    /// In the views from behind the car too
    bool outside = false;

    bool operator==(const CameraFeel&) const = default;
};

struct CameraFeelNow {
    /// Added to the field of view
    double widerDeg = 0.0;
    /// 0 to 1
    double darkening = 0.0;
    double blur = 0.0;
    /// 0 to 1, for onCarShake and airShake
    double shake = 0.0;
};

/// @param onCar whether the view is from the car, not from behind it
CameraFeelNow cameraFeelNow(const CameraFeel& wanted, bool onCar, double kmh);

} // namespace lcd
