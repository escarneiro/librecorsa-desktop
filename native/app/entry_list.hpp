#pragma once

#include <QString>

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lcd {

/// The car number and the team that a room's host gives each driver, by the driver's name: the same ones at
/// the next race night (the web's `entry-list.ts`)
class EntryList {
public:
    struct Entry {
        /// One to three digits; "07" and "7" are two
        std::optional<std::string> number{};
        std::optional<std::string> team{};

        bool operator==(const Entry&) const = default;
    };

    /// However the name was typed: case, spaces and width don't count
    static QString keyOf(const QString& name);

    /// @returns an empty one for a driver without any
    Entry of(std::string_view name) const;
    /// An empty one takes it away
    void set(std::string_view name, const Entry& entry);
    std::size_t size() const { return entries_.size(); }

    /// As the web keeps it, so that its list can be read too
    std::string write() const;
    /// @returns an empty list if it can't be read
    static EntryList read(std::string_view json);

private:
    struct Kept {
        QString key;
        QString name;
        Entry entry;
    };
    /// The latest change last
    std::vector<Kept> entries_;
};

} // namespace lcd
