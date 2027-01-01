#pragma once

#include "career/career.hpp"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

/// The careers as the web keeps them in the browser (`librecorsa.career`), in a file beside the settings
namespace lcd::career {

struct CareerSave {
    /// One of a later version, or damaged: never shown, and written back as it was
    struct Unread {
        std::string id;
        std::string json;

        bool operator==(const Unread&) const = default;
    };
    std::vector<Career> careers{};
    /// Shown when the screen opens
    std::optional<std::string> active{};
    /// Ids of deleted ones: another device's copy mustn't bring them back
    std::vector<std::string> removed{};
    std::vector<Unread> unread{};
    std::string other{};

    Career* find(std::string_view id);
    /// In the place of the one with its id, else last, and shown
    void put(Career career);
    void remove(const std::string& id);

    bool operator==(const CareerSave&) const = default;
};

/// None for what isn't such a save
std::optional<CareerSave> readCareers(std::string_view json);
std::string careersText(const CareerSave& save);

class CareerFile {
public:
    /// `career.json` in that folder
    explicit CareerFile(const std::filesystem::path& folder);

    CareerSave& save() { return save_; }
    const CareerSave& save() const { return save_; }
    /// A file that wasn't a save is moved aside first, to `career.json.unreadable`
    /// @throws std::runtime_error when it can't be written
    void write();

private:
    std::filesystem::path file_;
    CareerSave save_;
    bool unreadable_ = false;
};

} // namespace lcd::career
