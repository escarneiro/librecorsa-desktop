#pragma once

#include "content/car_driver.hpp"
#include "content/car_lamps.hpp"
#include "content/car_look.hpp"
#include "content/dash_page.hpp"
#include "content/gt3_dash.hpp"
#include "content/model.hpp"

#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace lcd {

/// The instruments of a converted car: the needles of its dials (`extFx.instruments`), its shift lights
/// (`revLeds`) and warning lamps, the texts of its digital dash (`digitalItems`), the figures of its odometer
/// (`extFx.odometers`) and its steering wheel's screen. As the web's `ported-wheel-dash.ts` and
/// `car-ext-displays.ts` have them, but for the odometer, which there covers the whole dial. And the dashes
/// of the GT3 cars that come with the game, known by their materials' names (`gt3-dash-display.ts`), and its
/// prototype's page in the steering wheel. Not
/// ported: the head units and race dashes of CSP's scripts (`extFx.displays`), the baked dashes of hosted
/// cars.
class CarDash {
public:
    CarDash() = default;
    /// Gives the model the screens' pictures, and nodes and meshes for those that are on none of its own:
    /// what it has keeps its place, the new things come last
    /// @param revLights CarData::revLights
    /// @param onWheel a prototype's page in its steering wheel, or null
    CarDash(Model& model, const std::array<double, 2>& revLights,
            const CarLook::WheelPage* onWheel = nullptr);

    /// A screen whose picture changes in this frame
    struct Change {
        /// In Model::textures
        std::size_t texture;
        /// The picture's, in pixels
        int width;
        int height;
        /// What the page is laid out in
        std::array<int, 2> units;
        Page page;
        /// What the page goes over, or nothing where it stands alone; lasts as long as the CarDash
        const Image* over;
    };
    struct Frame {
        /// Comes after the lamps', which it covers
        std::vector<PartGlow> glow;
        /// The nodes of its needles
        std::vector<CarDriver::Posed> needles;
        std::vector<Change> screens;
    };

    /// What goes on from one frame to the next; a new one for each car, and whenever the pictures are lost
    struct Memory {
        double milliseconds = 0.0;
        /// When the texts were last looked at
        std::optional<double> textsAt;
        std::optional<double> wheelAt;
        std::vector<std::optional<std::string>> said;
        std::optional<Page> wheel;
        WheelNotices notices;
        std::vector<std::optional<std::string>> driven;
        std::optional<double> dashAt;
        std::optional<Page> dash;
        DashMemory dashSaw;
        double kilometres = 0.0;
    };
    /// @param seconds since the last frame
    Frame update(Memory& memory, const DashReadings& now, const CarSurroundings& around, double seconds) const;

private:
    struct Place {
        std::size_t node;
        std::size_t part;
    };
    struct Needle {
        enum class Shows { Speed, Revs, Fuel, Water, Oil, Boost, Gear };
        Shows shows;
        std::size_t node;
        Placement rest;
        Vector3 axis;
        /// Value and degrees, rising in value; two at least
        std::vector<std::array<double, 2>> curve;
        double at(const CarReadings& car) const;
    };
    struct ShiftLight {
        double rpm;
        std::array<double, 3> colour;
        std::vector<Place> places;
    };
    struct WarningLamp {
        CarSignal signal;
        std::array<double, 3> light;
        double blinkHz;
        std::vector<std::pair<Place, PartGlow::Through>> places;
    };
    struct Text {
        DashText text;
        std::size_t texture;
        Place place;
        /// By day
        std::array<double, 3> light;
    };
    /// A dial's picture with odometers in it
    struct Dial {
        std::size_t texture;
        Image picture;
        std::vector<Odometer> odometers;
    };
    struct WheelScreen {
        std::size_t texture;
        Place place;
    };
    struct DashScreen {
        DashLayout layout;
        std::size_t texture;
        Place place;
    };

    std::array<double, 2> revLights_{};
    std::vector<Needle> needles_;
    std::vector<WarningLamp> warnings_;
    std::vector<ShiftLight> shiftLights_;
    double blinkRpm_;
    double blinkHz_ = 5.0;
    std::vector<Text> texts_;
    std::vector<Dial> dials_;
    std::optional<WheelScreen> wheel_;
    std::optional<DashScreen> dash_;
    /// The lights of a single-seater's wheel, which glow brighter with the revs
    struct RevGlow {
        Place place;
        std::array<double, 3> light;
    };
    std::vector<RevGlow> revGlows_;
    /// The lenses of a strip of shift lights, from the driver's left
    std::vector<Place> lenses_;
};

} // namespace lcd
