#include "content/recorded_drive.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <numbers>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>

// The file's layout is in tools/trace-recorder/README.md
namespace lcd {

namespace {

using Json = nlohmann::json;

constexpr std::string_view kMagic = "LCTRACE1";
/// The recorder's are 20 kB and half an hour at most: a damaged file must not fill the memory
constexpr std::uint32_t kLargestHeader = 16U << 20U;
constexpr std::size_t kMostRows = 1'000'000;
constexpr double kGravity = 9.81;

void read(std::ifstream& from, void* to, std::size_t bytes) {
    if (!from.read(static_cast<char*>(to), static_cast<std::streamsize>(bytes)))
        throw std::runtime_error("it is cut short");
}

/// Finds columns by name. Those that never change are in front of the rows; this lays them after each row's.
class Columns {
public:
    explicit Columns(const Json& header) {
        for (const char* list : {"columns", "constants"})
            for (const Json& column : header.at(list))
                names_.push_back(column.at("name").get<std::string>());
    }

    std::size_t operator[](const std::string& name) const {
        const auto found = std::ranges::find(names_, name);
        if (found == names_.end())
            throw std::runtime_error("it has no " + name + ": only recordings of a lap can be shown");
        return static_cast<std::size_t>(found - names_.begin());
    }
    std::size_t count() const { return names_.size(); }

private:
    std::vector<std::string> names_;
};

/// Where each part of a pose is in a row
class PoseReader {
public:
    explicit PoseReader(const Columns& columns)
        : position_(three(columns, "sim.worldPosition")), orientation_(three(columns, "sim.worldQuaternion")),
          orientationW_(columns["sim.worldQuaternion.w"]), velocity_(three(columns, "vehicle.velocity")),
          steering_(columns["sim.steerAngleNorm"]), longitudinalG_(columns["telemetry.lonG"]),
          lateralG_(columns["telemetry.latG"]), downforce_(columns["telemetry.downforceN"]),
          mass_(columns["vehicle.totalMassKg"]) {
        constexpr std::array<const char*, kWheels> names{"LF", "RF", "LR", "RR"};
        for (std::size_t i = 0; i < kWheels; i++) {
            const std::string wheel = std::string("wheel.") + names[i];
            wheels_[i] = {columns[wheel + ".hubY"], columns[wheel + ".steerRad"],
                          columns[wheel + ".rotationRad"]};
        }
    }

    CarPose operator()(std::span<const double> row) const {
        const auto vector = [&](const Three& at) { return Vector3{row[at[0]], row[at[1]], row[at[2]]}; };
        CarPose out;
        out.position = vector(position_);
        const Vector3 turn = vector(orientation_);
        out.orientation = {turn.x, turn.y, turn.z, row[orientationW_]};
        out.velocity = vector(velocity_);
        for (std::size_t i = 0; i < kWheels; i++)
            out.wheels[i] = {row[wheels_[i][0]], row[wheels_[i][1]], row[wheels_[i][2]], {}};
        out.steering = row[steering_];
        out.longitudinalG = row[longitudinalG_];
        // The recorded one is + to the left
        out.lateralG = -row[lateralG_];
        out.verticalG = 1.0 + row[downforce_] / (row[mass_] * kGravity);
        return out;
    }

private:
    using Three = std::array<std::size_t, 3>;
    static Three three(const Columns& columns, const std::string& name) {
        return {columns[name + ".x"], columns[name + ".y"], columns[name + ".z"]};
    }

    Three position_;
    Three orientation_;
    std::size_t orientationW_;
    Three velocity_;
    std::size_t steering_;
    std::size_t longitudinalG_;
    std::size_t lateralG_;
    std::size_t downforce_;
    std::size_t mass_;
    std::array<Three, kWheels> wheels_{};
};

/// A wheel's angle jumps back after each whole turn: the short way
double angleBetween(double a, double b, double t) {
    return a + std::remainder(b - a, 2.0 * std::numbers::pi) * t;
}

} // namespace

RecordedDrive::RecordedDrive(const std::filesystem::path& trace) {
    static_assert(std::endian::native == std::endian::little, "Traces are little-endian");
    try {
        std::ifstream file(trace, std::ios::binary);
        if (!file)
            throw std::runtime_error("it can't be opened");
        std::array<char, kMagic.size()> magic{};
        std::uint32_t headerBytes = 0;
        read(file, magic.data(), magic.size());
        read(file, &headerBytes, sizeof headerBytes);
        if (std::string_view(magic.data(), magic.size()) != kMagic || headerBytes > kLargestHeader)
            throw std::runtime_error("it isn't a trace");
        std::string text(headerBytes, ' ');
        read(file, text.data(), text.size());
        const Json header = Json::parse(text);

        const Columns columns(header);
        const PoseReader pose(columns);
        const std::size_t constants = header.at("constants").size();
        const auto rows = header.at("rows").get<std::size_t>();
        step_ = header.at("tickS").get<double>();
        if (rows < 2 || rows > kMostRows || !(step_ > 0.0))
            throw std::runtime_error("it has no drive in it");

        std::vector<double> row(columns.count());
        const std::size_t varying = row.size() - constants;
        read(file, row.data() + varying, constants * sizeof(double));
        for (std::size_t i = 0; i < rows; i++) {
            read(file, row.data(), varying * sizeof(double));
            poses_.push_back(pose(row));
            if (i == 0) {
                const Vector3 gravity{row[columns["vehicle.position.x"]], row[columns["vehicle.position.y"]],
                                      row[columns["vehicle.position.z"]]};
                shape_.gravityHeight = distance(gravity, poses_[0].position);
            }
        }
        const double front = row[columns["vehicle.cgToFrontM"]];
        const double rear = row[columns["vehicle.cgToRearM"]];
        shape_.wheelbase = front + rear;
        shape_.middle = (front - rear) / 2.0;
    } catch (const std::exception& e) {
        throw std::runtime_error("Can't play " + trace.string() + ": " + e.what());
    }
}

double RecordedDrive::length() const {
    return static_cast<double>(poses_.size() - 1) * step_;
}

CarPose RecordedDrive::at(double seconds) const {
    const double place = std::clamp(seconds, 0.0, length()) / step_;
    const std::size_t i = std::min(static_cast<std::size_t>(place), poses_.size() - 2);
    const double t = std::min(place - static_cast<double>(i), 1.0);
    const CarPose& a = poses_[i];
    const CarPose& b = poses_[i + 1];
    const auto mix = [t](double from, double to) { return from + (to - from) * t; };
    CarPose out;
    out.position = lerp(a.position, b.position, t);
    out.orientation = between(a.orientation, b.orientation, t);
    out.velocity = lerp(a.velocity, b.velocity, t);
    for (std::size_t w = 0; w < kWheels; w++)
        out.wheels[w] = {mix(a.wheels[w].hubHeight, b.wheels[w].hubHeight),
                         mix(a.wheels[w].steer, b.wheels[w].steer),
                         angleBetween(a.wheels[w].spin, b.wheels[w].spin, t),
                         {}};
    out.steering = mix(a.steering, b.steering);
    out.longitudinalG = mix(a.longitudinalG, b.longitudinalG);
    out.lateralG = mix(a.lateralG, b.lateralG);
    out.verticalG = mix(a.verticalG, b.verticalG);
    return out;
}

} // namespace lcd
