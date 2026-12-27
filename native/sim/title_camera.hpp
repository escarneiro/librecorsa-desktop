#pragma once

#include "sim/car_pose.hpp"

namespace lcd {

/// The camera behind the title screen: the car's front quarter, turning slowly all the way round it, fitted to the
/// part of the screen the menu leaves clear and moved across to it. The web version's showroom director
/// (src/lib/render/showroom-camera.ts) for its `title` backdrop, without the garage's other angles and filmed cuts.
class TitleCamera {
public:
    struct View {
        Vector3 position;
        Vector3 lookAt;
        Vector3 up;
        /// From the picture's bottom to its top
        double fieldOfViewDeg;
        /// Where the car sits across the picture, from its middle, as a share of its width (the web's `frameX`)
        double frameX;
    };

    /// Where the menu leaves the screen clear
    /// @param frameX the clear part's middle, from the screen's middle, as a share of its width
    /// @param space the clear part's share of the screen's width
    void frame(double frameX, double space);
    /// @param seconds since the last update
    /// @param wheelbase the car's, in metres: it is framed from its size
    /// @param width, height the picture's, in pixels
    View update(double seconds, const CarPose& car, double wheelbase, double width, double height);
    /// Starts over: straight to its angle at the next update
    void reset() { placed_ = false; }

private:
    double frameX_ = 0.0;
    double space_ = 1.0;
    bool placed_ = false;
    double eased_ = 0.0;
    double spin_ = 0.0;
    double yaw_ = 0.0;
    double pitch_ = 0.0;
    double radius_ = 0.0;
    double fieldOfViewDeg_ = 0.0;
    Vector3 aim_;
};

} // namespace lcd
