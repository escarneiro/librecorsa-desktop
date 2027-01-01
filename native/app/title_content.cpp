#include "app/title_content.hpp"

#include "app/browser_model.hpp"
#include "core/js_text.hpp"

#include <QPointF>
#include <QString>
#include <QVariantList>

#include <algorithm>
#include <cmath>
#include <limits>

namespace lcd {

namespace {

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
    if (n < 2)
        return {};
    // In driving order: a point-to-point course from its start, without the stretch that has no road
    const std::optional<PointToPoint>& course = data.pointToPoint;
    const std::size_t first =
        course ? static_cast<std::size_t>(std::ceil(course->startS / data.length * static_cast<double>(n))) % n : 0;
    std::vector<std::array<double, 2>> points;
    for (std::size_t k = 0; k < n; k++) {
        const std::size_t i = (first + k) % n;
        if (!course || !course->hasNoRoad(static_cast<double>(i) / static_cast<double>(n) * data.length))
            points.push_back({samples[i].position.x, samples[i].position.z});
    }
    // The start line's is sample 0's, wherever the course begins
    return circuitOutline(points, !course.has_value(),
                          std::array{samples[0].position.x, samples[0].position.z});
}

QVariantMap circuitOutline(const std::vector<std::array<double, 2>>& points, bool closed,
                           std::optional<std::array<double, 2>> start) {
    QVariantMap out;
    if (points.size() < 2)
        return out;
    double minX = std::numeric_limits<double>::infinity();
    double maxX = -minX;
    double minZ = minX;
    double maxZ = -minX;
    for (const auto& [x, z] : points) {
        minX = std::min(minX, x);
        maxX = std::max(maxX, x);
        minZ = std::min(minZ, z);
        maxZ = std::max(maxZ, z);
    }
    double span = std::max(maxX - minX, maxZ - minZ);
    if (span == 0.0)
        span = 1.0;
    const auto point = [&](const std::array<double, 2>& p) {
        return QPointF((p[0] - minX) / span * 1000.0, (p[1] - minZ) / span * 1000.0);
    };
    QVariantList shown;
    for (const auto& p : points)
        shown.append(point(p));
    out["points"] = shown;
    out["closed"] = closed;
    out["w"] = std::round((maxX - minX) / span * 1000.0);
    out["h"] = std::round((maxZ - minZ) / span * 1000.0);
    out["start"] = point(start.value_or(points.front()));
    return out;
}

void showLivery(QVariantMap& car, const ContentCar& listed, const CarSkins& kept) {
    const ManifestSkin* worn = wornSkin(listed, kept);
    car["id"] = text(listed.id);
    car["picture"] = carPicture(listed, worn);
    if (worn == nullptr)
        return;
    car["livery"] = text(worn->name);
    car["swatch"] = swatchOf(worn->swatch);
    car["skin"] = text(skinId(listed, *worn));
    car["skins"] = liveriesOf(listed);
}

QVariantMap titleContent(const Track& track, const ContentTrack* listed, const std::filesystem::path& model,
                         const std::optional<ModCar>& car, const ContentCar* listedCar) {
    const TrackData& data = track.data();
    QVariantMap circuit;
    circuit["name"] = text(data.name);
    circuit["city"] = text(data.city);
    circuit["lengthM"] = data.length;
    int turns = 0;
    for (const TrackDataSample& sample : data.samples)
        turns = std::max(turns, sample.turn);
    circuit["turns"] = turns;
    if (listed != nullptr) {
        circuit["layout"] = text(listed->layout);
        circuit["quality"] = text(listed->quality);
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
            shown["swatch"] = swatchOf(car->skins.front().swatch);
        }
    } else {
        shown["title"] = text(model.stem().string());
        shown["classId"] = QString("road");
    }
    if (listedCar) {
        shown["year"] = QString::fromStdString(js::text(listedCar->year));
        shown["quality"] = text(listedCar->quality);
        showLivery(shown, *listedCar, {});
    }
    return {{"circuit", circuit}, {"car", shown}};
}

} // namespace lcd
