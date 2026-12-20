#include "app/title_content.hpp"

#include <QPointF>
#include <QString>
#include <QVariantList>

#include <algorithm>
#include <cmath>
#include <limits>

namespace lcd {

namespace {

/// What the web's circuit list adds to a circuit's own file (`track-registry.ts`), by its folder's name
struct Listed {
    const char* folder;
    const char* layout;
    /// original, sim, sketchfab or mod
    const char* quality;
};
constexpr Listed kListed[] = {{"test_pad", "Full loop", "original"}};

/// The web's cars that run on one tyre (`onlyTyre` in vehicle-models.ts), by the id a mod's physics change
struct OnlyTyre {
    const char* base;
    const char* tyres;
};
constexpr OnlyTyre kOnlyTyre[] = {{"vw-scirocco-gtx", "Street tyres"}};

QString text(const std::string& from) {
    return QString::fromStdString(from);
}

} // namespace

QVariantMap circuitOutline(const Track& track) {
    const TrackData& data = track.data();
    const auto& samples = data.samples;
    const std::size_t n = samples.size();
    QVariantMap out;
    if (n < 2)
        return out;
    // In driving order: a point-to-point course from its start, without the stretch that has no road
    const std::optional<PointToPoint>& course = data.pointToPoint;
    const std::size_t first =
        course ? static_cast<std::size_t>(std::ceil(course->startS / data.length * static_cast<double>(n))) % n : 0;
    std::vector<std::size_t> order;
    for (std::size_t k = 0; k < n; k++) {
        const std::size_t i = (first + k) % n;
        if (!course || !course->hasNoRoad(static_cast<double>(i) / static_cast<double>(n) * data.length))
            order.push_back(i);
    }
    double minX = std::numeric_limits<double>::infinity();
    double maxX = -minX;
    double minZ = minX;
    double maxZ = -minX;
    for (const std::size_t i : order) {
        minX = std::min(minX, samples[i].position.x);
        maxX = std::max(maxX, samples[i].position.x);
        minZ = std::min(minZ, samples[i].position.z);
        maxZ = std::max(maxZ, samples[i].position.z);
    }
    double span = std::max(maxX - minX, maxZ - minZ);
    if (span == 0.0)
        span = 1.0;
    const auto point = [&](std::size_t i) {
        return QPointF((samples[i].position.x - minX) / span * 1000.0, (samples[i].position.z - minZ) / span * 1000.0);
    };
    QVariantList points;
    for (const std::size_t i : order)
        points.append(point(i));
    out["points"] = points;
    out["closed"] = !course.has_value();
    out["w"] = std::round((maxX - minX) / span * 1000.0);
    out["h"] = std::round((maxZ - minZ) / span * 1000.0);
    out["start"] = point(0);
    return out;
}

QVariantMap titleContent(const Track& track, const std::filesystem::path& trackFile,
                         const std::filesystem::path& model, const std::optional<ModCar>& car) {
    const TrackData& data = track.data();
    QVariantMap circuit;
    circuit["name"] = text(data.name);
    circuit["city"] = text(data.city);
    circuit["lengthM"] = data.length;
    int turns = 0;
    for (const TrackDataSample& sample : data.samples)
        turns = std::max(turns, sample.turn);
    circuit["turns"] = turns;
    const std::string folder = trackFile.parent_path().filename().string();
    for (const Listed& listed : kListed)
        if (folder == listed.folder) {
            circuit["layout"] = QString(listed.layout);
            circuit["quality"] = QString(listed.quality);
        }
    circuit["outline"] = circuitOutline(track);

    QVariantMap shown;
    if (car) {
        shown["title"] = text(car->title);
        shown["classId"] = text(car->classId);
        for (const OnlyTyre& only : kOnlyTyre)
            if (car->physicsBase == only.base)
                shown["tyres"] = QString(only.tyres);
        if (!car->skins.empty()) {
            shown["livery"] = text(car->skins.front().name);
            QVariantList swatch;
            for (const std::string& colour : car->skins.front().swatch)
                swatch.append(text(colour));
            shown["swatch"] = swatch;
        }
    } else {
        shown["title"] = text(model.stem().string());
        shown["classId"] = QString("road");
    }
    return {{"circuit", circuit}, {"car", shown}};
}

} // namespace lcd
