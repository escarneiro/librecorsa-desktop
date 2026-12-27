// A model's own windscreen wipers and what they wipe, in made-up cars
#include "content/car_wipers.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <string>
#include <vector>

namespace {

namespace made_wipers {

using namespace lcd;

constexpr double kPerDegree = std::numbers::pi / 180.0;
constexpr double kWidth = 1.4;
constexpr double kHeight = 0.7;

/// A car of a windscreen and rods that lie on it. Places are on the glass (m): across, up, and over it.
class Car {
public:
    /// @param bend how far the glass's sides lie behind its middle (m)
    explicit Car(double bend = 0.0) : bend_(bend) {
        glass.origin = {0.0, 1.0, 0.6};
        glass.across = {1.0, 0.0, 0.0};
        glass.up = {0.0, std::cos(1.0), -std::sin(1.0)};
        glass.out = cross(glass.across, glass.up);
        glass.left = -kWidth / 2.0;
        glass.right = kWidth / 2.0;
        glass.bottom = -kHeight / 2.0;
        glass.top = kHeight / 2.0;
        const std::size_t car = node("CAR", std::nullopt, placement({}, {}));
        model.roots = {car};
        model.scenes.push_back({"", "", {car}});
        model.shownScene = 0;
        constexpr std::uint32_t kAcross = 28;
        MeshPart sheet;
        for (std::uint32_t i = 0; i <= kAcross; i++)
            for (const double y : {0.0, kHeight}) {
                const double x = kWidth * i / kAcross;
                sheet.vertices.push_back(vertex(place({x, y, glassAt(x)})));
                if (i < kAcross && y == 0.0) {
                    const std::uint32_t at = i * 2;
                    sheet.indices.insert(sheet.indices.end(), {at, at + 2, at + 3, at, at + 3, at + 1});
                }
            }
        const std::size_t pane = node("GLASS", 0, placement({}, {}));
        model.nodes[pane].mesh = mesh(std::move(sheet));
        glass.parts = {{pane, 0}};
    }

    double glassAt(double x) const {
        const double aside = 2.0 * x / kWidth - 1.0;
        return -bend_ * aside * aside;
    }
    Vector3 place(const Vector3& onGlass) const {
        return glass.origin + glass.across * (glass.left + onGlass.x) +
               glass.up * (glass.bottom + onGlass.y) + glass.out * onGlass.z;
    }
    std::size_t node(const std::string& name, std::optional<std::size_t> parent, const Matrix& local) {
        Node out;
        out.name = name;
        out.local = local;
        out.parent = parent;
        model.nodes.push_back(out);
        if (parent)
            model.nodes[*parent].children.push_back(model.nodes.size() - 1);
        return model.nodes.size() - 1;
    }
    /// A node there, with the glass's axes as its own
    std::size_t hub(const std::string& name, const Vector3& onGlass, std::size_t parent = 0) {
        const Matrix world = multiply(placement(place(onGlass), {}), axes());
        return node(name, parent, multiply(inverted(model.worldMatrices()[parent]), world));
    }
    std::size_t rod(const std::string& name, std::size_t parent, const Vector3& from, const Vector3& to) {
        const Matrix own = inverted(model.worldMatrices()[parent]);
        MeshPart part;
        for (const double t : {0.0, 0.3, 1.0})
            part.vertices.push_back(vertex(transformed(place(from + (to - from) * t), own)));
        part.indices = {0, 1, 2};
        const std::size_t at = node(name, parent, placement({}, {}));
        model.nodes[at].mesh = mesh(std::move(part));
        return at;
    }
    /// To the left on the glass, by these angles at these times
    void turns(std::size_t node, const std::vector<float>& times, const std::vector<double>& degrees) {
        AnimationChannel channel{node, AnimationChannel::Path::Turn, false, times, {}};
        const Quaternion still = takenApart(model.nodes[node].local).turn;
        for (const double angle : degrees) {
            const Quaternion q = still * aroundAxis({0.0, 0.0, 1.0}, angle * kPerDegree);
            for (const double x : {q.x, q.y, q.z, q.w})
                channel.values.push_back(static_cast<float>(x));
        }
        if (model.animations.empty())
            model.animations.push_back({"ext_wiper", {}});
        model.animations[0].channels.push_back(std::move(channel));
    }
    void named(const std::string& nodes) {
        model.nodes[0].extras = R"({"extFx":{"version":1,"windscreen":{"wiperNodes":[)" + nodes + "]}}}";
    }

    /// How far a rod's ends are from where the blade is said to be, at the worst (m). Its height isn't looked
    /// at.
    double off(const CarWipers& wipers, std::size_t blade, std::size_t rod, double phase) const {
        const auto ends = endsOf(wipers, rod, phase);
        const WiperBlade& b = wipers.blades()[blade];
        const double angle = b.degreesAt(phase) * kPerDegree;
        const Vector3 way{std::cos(angle), std::sin(angle), 0.0};
        const Vector3 left{-way.y, way.x, 0.0};
        const Vector3 pivot{b.pivot[0] * kWidth, b.pivot[1] * kHeight, 0.0};
        const auto at = [&](double reach) {
            const double beside = b.beside * kHeight;
            return pivot + left * beside +
                   way * std::sqrt(std::max(0.0, reach * reach * kHeight * kHeight - beside * beside));
        };
        const auto apart = [](Vector3 a, const Vector3& c) {
            a.z = c.z;
            return length(a - c);
        };
        return std::max(apart(ends[0], at(b.inner)), apart(ends[1], at(b.outer)));
    }
    /// On the glass, as the rod was made
    std::array<Vector3, 2> endsOf(const CarWipers& wipers, std::size_t rod, double phase) const {
        Model posed = model;
        for (const CarDriver::Posed& p : wipers.pose(phase))
            posed.nodes[p.node].local = p.local;
        const Matrix world = posed.worldMatrices()[rod];
        const auto& corners = model.meshes[*model.nodes[rod].mesh].parts[0].vertices;
        const auto end = [&](const Vertex& v) {
            return glass.onGlass(transformed({v.position[0], v.position[1], v.position[2]}, world));
        };
        return {end(corners.front()), end(corners.back())};
    }

    Model model;
    Windscreen glass;

private:
    static Vertex vertex(const Vector3& at) {
        Vertex v{};
        v.position = {static_cast<float>(at.x), static_cast<float>(at.y), static_cast<float>(at.z)};
        return v;
    }
    std::size_t mesh(MeshPart part) {
        Mesh out;
        out.parts.push_back(std::move(part));
        model.meshes.push_back(std::move(out));
        return model.meshes.size() - 1;
    }
    Matrix axes() const {
        Matrix out = placement({}, {});
        const std::array<Vector3, 3> ways{glass.across, glass.up, glass.out};
        for (std::size_t i = 0; i < 3; i++) {
            out[i * 4] = ways[i].x;
            out[i * 4 + 1] = ways[i].y;
            out[i * 4 + 2] = ways[i].z;
        }
        return out;
    }

    double bend_;
};

bool poses(const CarWipers& wipers, std::size_t node, double phase = 0.4) {
    return std::ranges::count(wipers.pose(phase), node, &CarDriver::Posed::node) > 0;
}

} // namespace made_wipers
using namespace made_wipers;

} // namespace

TEST_CASE("an animated wiper wipes where its blades go") {
    Car car;
    // Two that go the same way, one with its blade beside the arm's line, faster out than back
    const std::size_t left = car.hub("L", {0.35, -0.04, 0.01});
    const std::size_t right = car.hub("R", {0.95, -0.02, 0.01});
    car.rod("ARM_L", left, {0.35, -0.04, 0.02}, {0.62, 0.02, 0.02});
    const std::size_t bladeLeft = car.rod("BLADE_L", left, {0.45, 0.03, 0.01}, {0.92, 0.09, 0.01});
    const std::size_t bladeRight = car.rod("BLADE_R", right, {1.05, 0.0, 0.01}, {1.38, 0.05, 0.01});
    const std::vector<float> times{0.0F, 0.6F, 2.0F};
    car.turns(left, times, {0.0, 85.0, 0.0});
    car.turns(right, times, {0.0, 70.0, 0.0});
    // The clip has a door too, a wiper behind, and one that hardly moves
    const std::size_t door = car.node("DOOR", 0, placement({0.8, 0.5, 0.0}, {}));
    car.turns(door, times, {0.0, 60.0, 0.0});
    const std::size_t rear = car.hub("REAR", {0.7, 0.3, -2.0});
    car.rod("BLADE_REAR", rear, {0.7, 0.3, -2.0}, {1.1, 0.3, -2.0});
    car.turns(rear, times, {0.0, 90.0, 0.0});
    const std::size_t lazy = car.hub("LAZY", {0.7, 0.1, 0.0});
    car.rod("LAZY_ROD", lazy, {0.7, 0.1, 0.0}, {1.1, 0.1, 0.0});
    car.turns(lazy, times, {0.0, 5.0, 0.0});

    const CarWipers wipers(car.model, car.glass);
    REQUIRE(wipers.blades().size() == 2);
    const WiperBlade& first = wipers.blades()[0];
    CHECK(first.pivot[0] * kWidth == doctest::Approx(0.35).epsilon(1e-4));
    CHECK(first.pivot[1] * kHeight == doctest::Approx(-0.04).epsilon(1e-4));
    CHECK(first.sweepDeg == doctest::Approx(85.0).epsilon(0.015));
    CHECK(std::abs(first.beside) > 0.02);
    CHECK(wipers.blades()[1].sweepDeg == doctest::Approx(70.0).epsilon(0.015));
    for (int k = 0; k <= 64; k++) {
        CAPTURE(k);
        CHECK(car.off(wipers, 0, bladeLeft, k / 64.0) < 2e-3);
        CHECK(car.off(wipers, 1, bladeRight, k / 64.0) < 2e-3);
    }
    // Out in less than a third of the stroke
    REQUIRE(first.turns().size() == 1);
    CHECK(first.turns()[0] == doctest::Approx(0.3).epsilon(0.05));
    CHECK(poses(wipers, left));
    CHECK(poses(wipers, right));
    CHECK(!poses(wipers, door));
    CHECK(!poses(wipers, rear));
    CHECK(!poses(wipers, lazy));
    // It parks where the model has it
    for (const CarDriver::Posed& p : wipers.pose(0.0))
        for (std::size_t i = 0; i < 16; i++)
            CHECK(p.local[i] == doctest::Approx(car.model.nodes[p.node].local[i]).epsilon(1e-6));
}

TEST_CASE("a wiper all in one part wipes along the line from its pivot") {
    Car car;
    const std::size_t hub = car.hub("HUB", {0.7, -0.05, 0.0});
    car.rod("WIPER", hub, {0.7, -0.03, 0.0}, {1.3, 0.0, 0.0});
    car.turns(hub, {0.0F, 1.0F, 2.0F}, {0.0, 120.0, 0.0});
    const CarWipers wipers(car.model, car.glass);
    REQUIRE(wipers.blades().size() == 1);
    const WiperBlade& blade = wipers.blades()[0];
    CHECK(std::abs(blade.beside) < 1e-3);
    CHECK(blade.inner == doctest::Approx(0.25 * blade.outer));
    CHECK(blade.parkDeg == doctest::Approx(std::atan2(0.05, 0.6) / kPerDegree).epsilon(0.01));
}

TEST_CASE("a blade on a linkage is wiped as if it turned about one place") {
    Car car;
    const std::size_t arm = car.hub("ARM", {0.7, -0.05, 0.0});
    car.rod("ARM_ROD", arm, {0.7, -0.05, 0.0}, {1.05, 0.05, 0.0});
    const std::size_t joint = car.hub("JOINT", {1.05, 0.05, 0.0}, arm);
    const std::size_t blade = car.rod("BLADE", joint, {0.85, 0.03, 0.0}, {1.35, 0.08, 0.0});
    car.turns(arm, {0.0F, 1.0F, 2.0F}, {0.0, 100.0, 0.0});
    car.turns(joint, {0.0F, 1.0F, 2.0F}, {0.0, -15.0, 0.0});
    const CarWipers wipers(car.model, car.glass);
    REQUIRE(wipers.blades().size() == 1);
    CHECK(wipers.blades()[0].sweepDeg == doctest::Approx(85.0).epsilon(0.01));
    CHECK(car.off(wipers, 0, blade, 0.0) < 2e-3);
    CHECK(car.off(wipers, 0, blade, 0.5) < 2e-3);
    for (int k = 0; k <= 32; k++)
        CHECK(car.off(wipers, 0, blade, k / 32.0) < 0.05);
}

TEST_CASE("a wiper without an animation turns over the glass") {
    const std::vector<double> phases{0.0, 0.05, 0.13, 0.25, 0.4, 0.5, 0.62, 0.75, 0.9, 1.0};
    SUBCASE("parked upright it goes to both sides") {
        for (const double bend : {0.0, 0.12}) {
            Car car(bend);
            const std::size_t holder =
                car.node("HOLDER", 0, placement({0.3, -0.4, 1.1}, aroundAxis({0.0, 1.0, 0.0}, 0.7)));
            const std::size_t wiper = car.rod("WIPER", holder, {0.68, -0.05, 0.01}, {0.72, 0.6, 0.01});
            car.rod("SCREW", 0, {0.68, -0.05, 0.02}, {0.68, 0.0, 0.02});
            car.named(R"("WIPER","SCREW")");
            const CarWipers wipers(car.model, car.glass);
            REQUIRE(wipers.blades().size() == 1);
            const WiperBlade& blade = wipers.blades()[0];
            CHECK(blade.sweepDeg > 60.0);
            CHECK(blade.sweepDeg <= 70.0);
            CHECK(blade.turns().size() == 2);
            CHECK(wipers.pose(0.0).empty());
            double least = kWidth;
            double most = 0.0;
            for (const double phase : phases) {
                CAPTURE(phase);
                const auto ends = car.endsOf(wipers, wiper, phase);
                least = std::min(least, ends[1].x);
                most = std::max(most, ends[1].x);
                // Its end follows the glass
                CHECK(std::abs(ends[1].z - car.glassAt(ends[1].x) - 0.01) < 0.012);
                CHECK(length(ends[0] - Vector3{0.68, -0.05, 0.01}) < 1e-6);
                if (bend == 0.0)
                    CHECK(std::abs(ends[1].x - (0.68 + blade.outer * kHeight *
                                                           std::cos(blade.degreesAt(phase) * kPerDegree))) <
                          1e-3);
            }
            CHECK(least > 0.0);
            CHECK(least < 0.2);
            CHECK(most < kWidth);
            CHECK(most > 1.2);
        }
    }
    SUBCASE("near a side it doesn't leave the glass") {
        for (const double from : {0.4, kWidth - 0.4}) {
            Car car;
            const std::size_t wiper = car.rod("WIPER", 0, {from, -0.05, 0.0}, {from, 0.6, 0.0});
            car.named(R"("WIPER")");
            const CarWipers wipers(car.model, car.glass);
            REQUIRE(wipers.blades().size() == 1);
            double nearest = kWidth;
            for (const double phase : phases) {
                const double x = car.endsOf(wipers, wiper, phase)[1].x;
                nearest = std::min({nearest, x, kWidth - x});
            }
            CHECK(nearest == doctest::Approx(0.03).epsilon(0.01).scale(0.0));
        }
    }
    SUBCASE("two that lie flat rise until they stand") {
        Car car;
        const std::size_t a = car.rod("WIPER_A", 0, {0.2, -0.02, 0.0}, {0.75, 0.02, 0.0});
        const std::size_t b = car.rod("WIPER_B", 0, {0.8, -0.02, 0.0}, {1.35, 0.02, 0.0});
        // What lies along the arm goes with it
        const std::size_t rubber = car.rod("RUBBER_A", 0, {0.35, 0.0, 0.01}, {0.74, 0.025, 0.01});
        // Too short for a wiper
        car.rod("NOZZLE", 0, {0.7, 0.2, 0.0}, {0.8, 0.2, 0.0});
        car.named(R"("WIPER_A","WIPER_B","RUBBER_A","NOZZLE")");
        const CarWipers wipers(car.model, car.glass);
        REQUIRE(wipers.blades().size() == 2);
        for (std::size_t i = 0; i < 2; i++) {
            const WiperBlade& blade = wipers.blades()[i];
            CHECK(blade.parkDeg + blade.sweepDeg == doctest::Approx(90.0));
            CHECK(blade.parkDeg > 3.5);
            CHECK(blade.parkDeg < 4.5);
        }
        for (const double phase : phases)
            CHECK(car.off(wipers, 0, rubber, phase) < 2e-3);
        CHECK(std::abs(car.endsOf(wipers, a, 0.5)[1].x - 0.2) < 0.01);
        CHECK(std::abs(car.endsOf(wipers, b, 0.5)[1].x - 0.8) < 1e-4);
        CHECK(car.endsOf(wipers, a, 0.5)[1].y > 0.5);
    }
    SUBCASE("a single flat one goes over to the other side") {
        Car car;
        const std::size_t wiper = car.rod("WIPER", 0, {0.7, -0.02, 0.0}, {1.25, 0.03, 0.0});
        car.named(R"("WIPER")");
        const CarWipers wipers(car.model, car.glass);
        REQUIRE(wipers.blades().size() == 1);
        const auto ends = car.endsOf(wipers, wiper, 0.5);
        CHECK(ends[1].x == doctest::Approx(0.15).epsilon(1e-3));
        CHECK(ends[1].y == doctest::Approx(0.03).epsilon(1e-3));
        // Its arm is most of what is near the pivot
        CHECK(wipers.blades()[0].inner == doctest::Approx(0.25 * wipers.blades()[0].outer));
    }
}

TEST_CASE("a car without wipers on its windscreen has none") {
    Car car;
    CHECK(CarWipers(car.model, car.glass).blades().empty());
    CHECK(CarWipers().pose(0.4).empty());
    car.rod("REAR", 0, {0.4, 0.3, -2.0}, {0.9, 0.3, -2.0});
    car.rod("UNNAMED", 0, {0.4, 0.0, 0.0}, {0.9, 0.0, 0.0});
    car.named(R"("REAR")");
    const CarWipers wipers(car.model, car.glass);
    CHECK(wipers.blades().empty());
    CHECK(wipers.pose(0.4).empty());
}
