// The player's last races and totals against the web version's (tests/driver_record_reference.json, from
// tools/driver-record-reference.ts), and their files

#include "content/driver_record.hpp"
#include "content/whole_file.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <unistd.h>
#include <vector>

namespace {

using namespace lcd;
using Json = nlohmann::json;

/// A folder of its own, gone afterwards
struct Folder {
    Folder()
        : path(std::filesystem::temp_directory_path() / ("lcd-driver-record-" + std::to_string(getpid()))) {
        std::filesystem::remove_all(path);
        std::filesystem::create_directories(path);
    }
    ~Folder() { std::filesystem::remove_all(path); }
    Folder(const Folder&) = delete;
    Folder& operator=(const Folder&) = delete;
    std::filesystem::path path;
};

std::optional<double> numberOf(const Json& value) {
    return value.is_null() ? std::nullopt : std::optional(value.get<double>());
}

void play(DriverRecord& record, const Json& op) {
    if (op.at("what") == "time") {
        record.drove(op.at("value"), op.at("car"), op.at("track"));
    } else if (op.at("what") == "lap") {
        record.drove(op.at("value").get<double>());
    } else {
        std::vector<RaceResult> results;
        for (const Json& one : op.at("results"))
            results.push_back({.car = results.size(),
                               .player = one[0],
                               .grid = one[1].get<std::size_t>() - 1,
                               .time = numberOf(one[2]),
                               .best = numberOf(one[3]),
                               .penalty = one[4],
                               .out = one[5]});
        std::optional<RaceRecord> race = raceRecordOf(results, op.at("closed"));
        if (!race)
            return;
        race->id = op.at("id");
        race->at = op.at("at");
        race->carId = op.at("car");
        race->trackId = op.at("track");
        record.raced(*race, playerHasFastest(results));
    }
}

} // namespace

TEST_CASE("the player's races and totals are the web's") {
    std::ifstream in(std::filesystem::path(LCD_REPOSITORY) / "native/tests/driver_record_reference.json");
    const Json reference = Json::parse(in);
    REQUIRE(reference.at("sessions").size() == 44);
    int n = 0;
    for (const Json& session : reference.at("sessions")) {
        CAPTURE(n);
        n++;
        const Folder folder;
        const Json& before = session.at("before");
        if (before.at("races").is_string())
            writeWhole(folder.path / "races.json", before.at("races"));
        if (before.at("stats").is_string())
            writeWhole(folder.path / "driver.json", before.at("stats"));
        DriverRecord record(folder.path);
        CHECK(racesText(record.races()) == session.at("read").at("races").get<std::string>());
        CHECK(statsText(record.stats()) == session.at("read").at("stats").get<std::string>());
        for (const Json& op : session.at("ops"))
            play(record, op);
        CHECK(racesText(record.races()) == session.at("races").get<std::string>());
        CHECK(statsText(record.stats()) == session.at("stats").get<std::string>());
        REQUIRE(record.races().size() == session.at("gained").size());
        for (std::size_t i = 0; i < record.races().size(); i++)
            CHECK(placesGained(record.races()[i]) == numberOf(session.at("gained")[i]));
        CHECK(record.stats().averageFinish() == numberOf(session.at("average")));
        CHECK(mostDriven(record.stats().cars) == session.at("car").get<std::string>());
        CHECK(mostDriven(record.stats().tracks) == session.at("track").get<std::string>());

        // After a restart it is all there, and only what changed was written
        record.save();
        const DriverRecord again(folder.path);
        CHECK(again.races() == record.races());
        CHECK(again.stats() == record.stats());
        if (session.at("ops").empty() && before.at("stats").is_null())
            CHECK_FALSE(std::filesystem::exists(folder.path / "driver.json"));
    }
}

TEST_CASE("the player's totals that can't be written say so") {
    const Folder folder;
    writeWhole(folder.path / "file", "");
    DriverRecord record(folder.path / "file" / "in it");
    record.save();
    record.drove(5.0, "a", "b");
    CHECK_THROWS_AS(record.save(), std::runtime_error);
    CHECK(record.stats().driven == 5.0);
}
