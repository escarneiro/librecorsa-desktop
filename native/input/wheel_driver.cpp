#include "input/wheel_driver.hpp"

#include <charconv>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <system_error>

namespace lcd {

namespace {

// A wheel turns at least this far, and no wheel turns further (degrees)
constexpr double kLeastRotation = 40.0;
constexpr double kMostRotation = 3600.0;

} // namespace

std::optional<std::string> rotationFile(std::string_view devicePath, std::string_view system) {
    namespace fs = std::filesystem;
    const std::string name = fs::path(devicePath).filename().string();
    fs::path file;
    if (name.starts_with("event"))
        // The input device's parent is the HID device
        file = fs::path(system) / "class" / "input" / name / "device" / "device" / "range";
    else if (name.starts_with("hidraw"))
        file = fs::path(system) / "class" / "hidraw" / name / "device" / "range";
    else
        return std::nullopt;
    std::error_code error;
    if (!fs::is_regular_file(file, error))
        return std::nullopt;
    return file.string();
}

std::optional<double> readRotation(const std::string& file) {
    std::ifstream in(file);
    const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    const std::size_t start = text.find_first_not_of(" \t");
    if (start == std::string::npos)
        return std::nullopt;
    int degrees = 0;
    const char* first = text.data() + start;
    const char* last = text.data() + text.size();
    const auto [end, error] = std::from_chars(first, last, degrees);
    // Nothing but blanks after it
    if (error != std::errc{} || text.find_first_not_of(" \t\n", static_cast<std::size_t>(end - text.data())) != std::string::npos)
        return std::nullopt;
    if (degrees < kLeastRotation || degrees > kMostRotation)
        return std::nullopt;
    return static_cast<double>(degrees);
}

} // namespace lcd
