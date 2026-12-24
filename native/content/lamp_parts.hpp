#pragma once

#include "content/model.hpp"
#include "content/three_tree.hpp"

#include <array>
#include <cstddef>
#include <limits>
#include <optional>
#include <regex>
#include <string>
#include <vector>

namespace lcd {

// How the lamps of a converted car are found among its parts, for all that lights them (car_lamps, headlamps)

struct LampBox {
    Vector3 low{std::numeric_limits<double>::infinity(), std::numeric_limits<double>::infinity(),
                std::numeric_limits<double>::infinity()};
    Vector3 high{-std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity(),
                 -std::numeric_limits<double>::infinity()};

    void add(const Vector3& p);
    bool empty() const { return !(low.x <= high.x); }
    Vector3 middle() const {
        return {(low.x + high.x) * 0.5, (low.y + high.y) * 0.5, (low.z + high.z) * 0.5};
    }
};

/// The box in the car's space around the box in the part's own: Three.js's Box3.applyMatrix4
LampBox boxOf(const Model& model, const ThreeObject& mesh);

/// Whether it is around the driver's eye, as far as the dash, the seat, the switches and the roof
bool inCabin(const Vector3& at, const std::array<double, 3>& eye);
bool inCabin(const Model& model, const ThreeTree& tree, std::size_t object, const std::array<double, 3>& eye);

/// A part of a mesh that could be a lamp
struct LampSlot {
    std::size_t object;
    std::vector<std::string> keys;
    std::string material;
};
/// Those on the car's body, but for parts without light (Three.js's MeshBasicMaterial)
std::vector<LampSlot> lampSlots(const Model& model, const ThreeTree& tree);
Material materialOf(const Model& model, const ThreeObject& mesh);
/// Those of one of the nodes and of one of the materials; without any such, those of either
std::vector<std::size_t> slotsOf(const std::vector<LampSlot>& slots, const std::vector<std::string>& nodes,
                                 const std::vector<std::string>& materials);

/// Whether it is the steering wheel or on it
bool onSteeringWheel(const ThreeTree& tree, std::size_t object);

bool hasWord(const std::string& name, const std::regex& what);

} // namespace lcd
