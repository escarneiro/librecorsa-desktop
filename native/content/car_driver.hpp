#pragma once

#include "content/model.hpp"

#include <optional>
#include <string>
#include <vector>

namespace lcd {

/// The driver in a converted car (the `DRIVER` node that scripts/cars/ac_driver.py writes), as the web's
/// ported-driver.ts brings it to life: the arms follow the steering wheel, a gear change flexes the shifting hand's
/// fingers, and the head turns into a corner and leans with the car, where the mod says so.
class CarDriver {
public:
    /// @returns nothing for a model without such a driver
    static std::optional<CarDriver> in(const Model& model);

    /// What the car does
    struct Movement {
        int gear = 0;
        /// + turning right
        double lateralG = 0.0;
        /// + speeding up
        double longitudinalG = 0.0;
    };
    struct Frame {
        /// The steering wheel's turn in degrees, + to the right
        double rimDeg = 0.0;
        /// None for a car that nobody drives
        std::optional<Movement> movement;
        /// Since the last one
        double seconds = 0.0;
    };
    /// What goes on from one frame to the next; a new one for each car
    struct Memory {
        std::optional<int> lastGear;
        bool shifting = false;
        bool shiftUp = false;
        double shiftSeconds = 0.0;
        /// Of the head (degrees)
        double yaw = 0.0;
        double roll = 0.0;
        double pitch = 0.0;
    };
    struct Posed {
        /// In Model::nodes
        std::size_t node;
        /// To its parent's space, in place of Node::local
        Matrix local;
    };
    /// The nodes that move, in this frame
    std::vector<Posed> pose(Memory& memory, const Frame& frame) const;

    /// Not to be drawn from the driver's own eye: the helmet and face
    const std::vector<std::size_t>& head() const { return head_; }
    /// The suit, gloves and the like, which the setting "Driver body" shows from there
    const std::vector<std::size_t>& body() const { return body_; }

private:
    struct Joint {
        std::size_t node;
        Placement rest;
        std::optional<std::size_t> steer;
        std::optional<std::size_t> up;
        std::optional<std::size_t> down;
    };
    struct Clip {
        /// One for each moved node
        struct Track {
            std::size_t node;
            std::vector<AnimationChannel> channels;
        };
        std::vector<Track> tracks;
        double duration = 0.0;
    };
    struct HeadTurn {
        /// In joints_
        std::size_t joint;
        /// The nodes between the driver and the head, in joints_, from the top
        std::vector<std::size_t> above;
        double filter;
        double maxG;
        double rollDeg;
        double pitchDeg;
        double yawDeg;
    };
    struct ShiftTimes {
        double forwardMs;
        double heldMs;
        double backMs;
    };

    static Clip clipOf(const Model& model, const std::string& name, const std::vector<bool>& ofDriver);
    std::size_t jointOf(const Model& model, std::size_t node);

    std::vector<Joint> joints_;
    Clip steer_;
    double clipLockDeg_ = 0.0;
    Clip up_;
    Clip down_;
    std::optional<ShiftTimes> shift_;
    std::optional<HeadTurn> headTurn_;
    std::vector<std::size_t> head_;
    std::vector<std::size_t> body_;
};

/// Hides the driver's simple stand-in, which a converted car has beside the driver for when it is far off
void hideDistantDriver(Model& model);

} // namespace lcd
