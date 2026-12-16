#include "core/matrix.hpp"
#include "fingerprint.hpp"

#include <doctest/doctest.h>

#include <initializer_list>
#include <string>
#include <string_view>

namespace {

#include "vector_reference.inc"

// Braces, as these take the inputs in order. A function's arguments may come in any.
lcd::Vector3 vector(Inputs& in, std::uint32_t i) {
    return {in.at(i), in.at(i), in.at(i)};
}

lcd::Quaternion turn(Inputs& in, std::uint32_t i) {
    return {in.at(i), in.at(i), in.at(i), in.at(i)};
}

lcd::Matrix matrix(Inputs& in, std::uint32_t i) {
    lcd::Matrix m{};
    for (double& element : m)
        element = in.at(i);
    if ((i & 16u) != 0) {
        m[3] = m[7] = m[11] = 0.0;
        m[15] = 1.0;
    }
    return m;
}

void add(Fingerprint& to, double v) {
    to.add(v);
}
void add(Fingerprint& to, const lcd::Vector3& v) {
    for (const double part : {v.x, v.y, v.z})
        to.add(part);
}
void add(Fingerprint& to, const lcd::Quaternion& q) {
    for (const double part : {q.x, q.y, q.z, q.w})
        to.add(part);
}
void add(Fingerprint& to, const lcd::Matrix& m) {
    for (const double part : m)
        to.add(part);
}

/// Adds what the function makes of the next inputs, taken in the order of tools/vector-reference.ts
void addResult(Fingerprint& to, std::string_view name, Inputs& in, std::uint32_t i) {
    // Numbers
    if (name == "clamp" || name == "mix" || name == "smoothStep") {
        const auto [a, b, c] = vector(in, i);
        return add(to, name == "clamp" ? lcd::clamp(a, b, c)
                       : name == "mix" ? lcd::mix(a, b, c)
                                       : lcd::smoothStep(a, b, c));
    }
    if (name == "fromAngles") {
        const auto [x, y, z] = vector(in, i);
        return add(to, lcd::fromAngles(x, y, z));
    }

    // Matrices
    if (name == "matrixMultiply") {
        const lcd::Matrix a = matrix(in, i);
        return add(to, lcd::multiply(a, matrix(in, i)));
    }
    if (name == "matrixInverted")
        return add(to, lcd::inverted(matrix(in, i)));
    if (name == "column")
        return add(to, lcd::column(matrix(in, i), i % 3));

    // Turns
    if (name == "turnInverted")
        return add(to, lcd::inverted(turn(in, i)));
    if (name == "turnLength")
        return add(to, lcd::length(turn(in, i)));
    if (name == "turnNormalized")
        return add(to, lcd::normalized(turn(in, i)));
    if (name == "rotation")
        return add(to, lcd::placement({}, turn(in, i)));
    if (name == "turnMultiply") {
        const lcd::Quaternion a = turn(in, i);
        return add(to, a * turn(in, i));
    }

    // A vector, and something else
    const lcd::Vector3 a = vector(in, i);
    if (name == "scale")
        return add(to, a * in.at(i));
    if (name == "divide")
        return add(to, a / in.at(i));
    if (name == "lengthSquared")
        return add(to, lcd::lengthSquared(a));
    if (name == "length")
        return add(to, lcd::length(a));
    if (name == "normalized")
        return add(to, lcd::normalized(a));
    if (name == "aroundAxis")
        return add(to, lcd::aroundAxis(a, in.at(i)));
    if (name == "rotated")
        return add(to, lcd::rotated(a, turn(in, i)));
    if (name == "transformed")
        return add(to, lcd::transformed(a, matrix(in, i)));
    if (name == "placement") {
        const lcd::Quaternion q = turn(in, i);
        return add(to, lcd::placement(a, q, vector(in, i)));
    }

    // Two vectors
    const lcd::Vector3 b = vector(in, i);
    if (name == "add")
        return add(to, a + b);
    if (name == "subtract")
        return add(to, a - b);
    if (name == "addScaled")
        return add(to, a + b * in.at(i));
    if (name == "dot")
        return add(to, lcd::dot(a, b));
    if (name == "cross")
        return add(to, lcd::cross(a, b));
    if (name == "distance")
        return add(to, lcd::distance(a, b));
    if (name == "lerp")
        return add(to, lcd::lerp(a, b, in.at(i)));
    FAIL("no such function: ", std::string(name));
}

doctest::Approx about(double value) {
    return doctest::Approx(value).epsilon(1e-12).scale(1.0);
}

} // namespace

TEST_CASE("every vector, turn and matrix operation gives Three.js's results to the last bit") {
    for (const Reference& r : kReferences) {
        Inputs in;
        Fingerprint results;
        for (std::uint32_t i = 0; i < kReferenceCount; i++)
            addResult(results, r.name, in, i);
        CHECK_MESSAGE(results.matches(r), std::string(r.name));
    }
}

TEST_CASE("turns and matrices agree, and go back") {
    const lcd::Quaternion q = lcd::fromAngles(0.3, -2.0, 0.1);
    const lcd::Vector3 p{1.0, -2.0, 3.0};
    const lcd::Matrix m = lcd::placement({5.0, 6.0, 7.0}, q, {2.0, 2.0, 2.0});
    const lcd::Vector3 there = lcd::transformed(p, m);
    CHECK(lcd::distance(there, lcd::rotated(p * 2.0, q) + lcd::Vector3{5.0, 6.0, 7.0}) == about(0.0));
    CHECK(lcd::distance(lcd::transformed(there, lcd::inverted(m)), p) == about(0.0));
    CHECK(lcd::distance(lcd::rotated(lcd::rotated(p, q), lcd::inverted(q)), p) == about(0.0));
    // A quarter turn around y takes z to x, as a car's heading does
    const lcd::Vector3 ahead =
        lcd::rotated({0.0, 0.0, 1.0}, lcd::aroundAxis({0.0, 1.0, 0.0}, 1.5707963267948966));
    CHECK(ahead.x == about(1.0));
    CHECK(ahead.z == about(0.0));
}
