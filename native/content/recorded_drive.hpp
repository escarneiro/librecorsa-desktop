#pragma once

#include "sim/car_pose.hpp"

#include <filesystem>
#include <vector>

namespace lcd {

/// A drive of the web version's car, from a trace that tools/trace-recorder made of a lap
class RecordedDrive {
public:
    /// @throws std::runtime_error when it can't be read, or lacks something
    explicit RecordedDrive(const std::filesystem::path& trace);

    const CarShape& shape() const { return shape_; }
    /// Seconds from its first moment to its last
    double length() const;
    /// @param seconds from the start; before and after the drive, its first and last moment
    CarPose at(double seconds) const;

private:
    CarShape shape_;
    /// Seconds from one pose to the next
    double step_ = 0.0;
    std::vector<CarPose> poses_;
};

} // namespace lcd
