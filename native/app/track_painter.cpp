#include "app/track_painter.hpp"

#include "sim/puddles.hpp"
#include "sim/speed_plan.hpp"

#include <QFont>
#include <QFontMetricsF>
#include <QImage>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPolygonF>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
#include <limits>
#include <random>
#include <utility>
#include <vector>

// The colours and measures are those of the canvases in the web's src/lib/scene-builder.ts
namespace lcd {

namespace {

constexpr QColor kLime(0xcc, 0xff, 0x00);
constexpr QColor kRed(0xff, 0x2a, 0x3c);
constexpr QColor kCharcoal(0x11, 0x15, 0x1d);

QColor withAlpha(QColor colour, double alpha) {
    colour.setAlphaF(static_cast<float>(alpha));
    return colour;
}

QImage canvas(int width, int height, const QColor& colour) {
    QImage out(width, height, QImage::Format_RGBA8888);
    out.fill(colour);
    return out;
}

Image toImage(const QImage& from) {
    Image out{from.width(), from.height(), {}};
    const auto row = static_cast<std::size_t>(from.width()) * 4;
    out.pixels.resize(row * static_cast<std::size_t>(from.height()));
    for (int y = 0; y < from.height(); y++)
        std::memcpy(out.pixels.data() + static_cast<std::size_t>(y) * row, from.constScanLine(y), row);
    return out;
}

QFont font(int pixels, int weight) {
    QFont out; // The system's
    out.setPixelSize(pixels);
    out.setWeight(static_cast<QFont::Weight>(weight));
    return out;
}

/// Text with its middle here
void write(QPainter& to, const QFont& in, const QColor& colour, QPointF middle, const QString& text) {
    to.setFont(in);
    to.setPen(colour);
    const QSizeF room(2000.0, 400.0);
    to.drawText(QRectF(middle - QPointF(room.width() / 2, room.height() / 2), room), Qt::AlignCenter, text);
}

/// 30 m of asphalt with a white line at each edge, darker where the cars drive
QImage paintRoad() {
    QImage out = canvas(1024, 1024, QColor(0x28, 0x2c, 0x37));
    QPainter painter(&out);
    std::mt19937 random(1958);
    for (int i = 0; i < 36'000; i++) {
        const int x = static_cast<int>(random() % 1024);
        const int y = static_cast<int>(random() % 1024);
        const int v = 32 + static_cast<int>(random() % 28);
        painter.fillRect(x, y, 2, 2, QColor(v, v + 2, v + 5));
    }
    QLinearGradient worn(180, 0, 844, 0);
    const QColor dark(12, 14, 18);
    worn.setColorAt(0.0, withAlpha(dark, 0.0));
    worn.setColorAt(0.35, withAlpha(dark, 0.28));
    worn.setColorAt(0.5, withAlpha(dark, 0.42));
    worn.setColorAt(0.65, withAlpha(dark, 0.28));
    worn.setColorAt(1.0, withAlpha(dark, 0.0));
    painter.fillRect(180, 0, 664, 1024, worn);
    for (const int x : {16, 990})
        painter.fillRect(x, 0, 18, 1024, QColor(0xf8, 0xfa, 0xfc));
    return out;
}

/// The left run-off in the left half, whose road is on its right, and the right one in the other
QImage paintRunoff() {
    QImage out = canvas(1024, 1024, QColor(0x35, 0x3b, 0x45));
    QPainter painter(&out);
    painter.setRenderHint(QPainter::Antialiasing);
    for (const bool left : {true, false}) {
        const int start = left ? 0 : 512;
        for (int i = 0; i < 6000; i++) {
            const int v = 46 + i * 31 % 24;
            painter.fillRect(start + i * 7919 % 512, static_cast<int>(i * 104'729LL % 1024), 2, 2,
                             QColor(v, v + 4, v + 9));
        }
        // Stripes, by their distance from the road
        const auto stripe = [&](int from, int width, const QColor& colour) {
            painter.fillRect(left ? 512 - from - width : 512 + from, 0, width, 1024, colour);
        };
        stripe(0, 14, QColor(0xe2, 0xe8, 0xf0));
        stripe(14, 38, QColor(0x26, 0x2b, 0x33));
        stripe(52, 10, kLime);
        stripe(450, 62, QColor(0x18, 0x1c, 0x24));
        stripe(450, 10, kRed);

        painter.save();
        painter.translate(start + 256, 512);
        painter.rotate(left ? 90 : -90);
        write(painter, font(84, QFont::Black), withAlpha(QColor(248, 250, 252), 0.82), {0, -28},
              "LIBRECORSA.ORG");
        painter.fillRect(-390, 24, 780, 10, withAlpha(kLime, 0.9));
        write(painter, font(32, QFont::Bold), withAlpha(kLime, 0.85), {0, 62},
              "FREE BROWSER RACING SIM  •  LIBRECORSA.ORG");
        painter.restore();
    }
    return out;
}

QImage paintGrass() {
    QImage out = canvas(1024, 1024, QColor(0x3a, 0x52, 0x32));
    QPainter painter(&out);
    painter.setRenderHint(QPainter::Antialiasing);
    // Mown in stripes
    for (int x = 0; x < 1024; x += 64)
        painter.fillRect(x, 0, 32, 1024, withAlpha(Qt::white, 0.035));
    for (int i = 0; i < 16'000; i++) {
        const int d = i * 17 % 18;
        painter.fillRect(i * 7919 % 1024, static_cast<int>(i * 104'729LL % 1024), 2, 2,
                         QColor(50 + d, 74 + d, 42 + d));
    }
    for (const int y : {340, 720})
        write(painter, font(88, QFont::Black), withAlpha(QColor(236, 245, 228), 0.22),
              {512.0, static_cast<double>(y)}, "LIBRECORSA.ORG");
    return out;
}

/// A dark board and a light one
QImage paintBoards() {
    QImage out = canvas(2048, 256, kCharcoal);
    QPainter painter(&out);
    painter.setRenderHint(QPainter::Antialiasing);
    const auto board = [&](int start, const QColor& ground, const QColor& edge, const QColor& wedge,
                           const QColor& name, const QColor& ending) {
        painter.fillRect(start, 0, 1024, 256, ground);
        painter.fillRect(start, 0, 1024, 18, edge);
        painter.fillRect(start, 238, 1024, 18, edge);
        painter.setPen(Qt::NoPen);
        painter.setBrush(wedge);
        painter.drawPolygon(QPolygonF(
            {QPointF(start, 18), QPointF(start + 54, 18), QPointF(start + 26, 238), QPointF(start, 238)}));
        const QFont in = font(96, QFont::Black);
        const double first = QFontMetricsF(in).horizontalAdvance("LIBRECORSA");
        const double second = QFontMetricsF(in).horizontalAdvance(".ORG");
        const double x = start + 540 - (first + second) / 2;
        write(painter, in, name, {x + first / 2, 132}, "LIBRECORSA");
        write(painter, in, ending, {x + first + second / 2, 132}, ".ORG");
    };
    board(0, kCharcoal, kLime, kRed, QColor(0xf8, 0xfa, 0xfc), kLime);
    board(1024, QColor(0xf4, 0xf7, 0xfb), kCharcoal, kLime, kCharcoal, QColor(0xdc, 0x26, 0x26));
    return out;
}

} // namespace

TrackPictures paintTrackPictures() {
    return {toImage(paintRoad()), toImage(paintRunoff()), toImage(paintGrass()), toImage(paintBoards())};
}

namespace {

/// How well the road holds water, as green over what is there. Where strips meet they lie over each other,
/// and the higher value stays: else their smoothed edges would leave dark seams.
/// @param toPicture from the world, level
void paintPuddles(QPainter& painter, const Track& track, double pixelsPerMetre,
                  const std::function<QPointF(double, double)>& toPicture) {
    /// Farther apart than this two samples have no road between them: where an open road ends (m)
    constexpr double farthest = 8.0 * Puddles::kStep;
    const Puddles puddles = findPuddles(track.samples());
    const std::size_t count = puddles.samples.size();
    if (track.samples().size() < 2)
        return;
    painter.setPen(Qt::NoPen);
    painter.setCompositionMode(QPainter::CompositionMode_Lighten);
    const double overlap = 1.2 / pixelsPerMetre;
    for (std::size_t i = 0; i < count; i++) {
        const std::size_t next = (i + 1) % count;
        const TrackSample& a = track.samples()[puddles.samples[i]];
        const TrackSample& b = track.samples()[puddles.samples[next]];
        const double x = b.position.x - a.position.x;
        const double z = b.position.z - a.position.z;
        const double length = std::hypot(x, z);
        if (!(length > 0.0) || length > farthest)
            continue;
        const auto at = [&](const TrackSample& s, std::size_t sample, double across, double past) {
            const double lateral = across * puddles.halfWidths[sample];
            return toPicture(s.position.x + s.binormal.x * lateral + x / length * past,
                             s.position.z + s.binormal.z * lateral + z / length * past);
        };
        for (std::size_t j = 0; j < Puddles::kStrips; j++) {
            const float share = puddles.strips[i * Puddles::kStrips + j];
            if (share <= 0.0F)
                continue;
            const double wide = 2.0 / Puddles::kStrips;
            const double left = -1.0 + wide * static_cast<double>(j) - 0.35 * wide;
            const double right = left + 1.7 * wide;
            painter.setBrush(QColor(0, static_cast<int>(std::lround(std::min(1.0F, share) * 255.0F)), 0));
            painter.drawConvexPolygon(QPolygonF{{at(a, i, left, 0.0), at(b, next, left, overlap),
                                                 at(b, next, right, overlap), at(a, i, right, 0.0)}});
        }
    }
}

} // namespace

RubberLine paintRubberLine(const Track& track, int side) {
    /// Of the ground around the line (m)
    constexpr double margin = 40.0;
    /// Of the line's darkest part (m)
    constexpr double core = 2.2;
    constexpr double inf = std::numeric_limits<double>::infinity();
    std::vector<std::pair<double, double>> line;
    double lowX = inf;
    double highX = -inf;
    double lowZ = inf;
    double highZ = -inf;
    for (const TrackSample& s : track.samples()) {
        const double right = lineOffset(s, RacingLine::F1);
        const auto& [x, z] =
            line.emplace_back(s.position.x + s.binormal.x * right, s.position.z + s.binormal.z * right);
        lowX = std::min(lowX, x);
        highX = std::max(highX, x);
        lowZ = std::min(lowZ, z);
        highZ = std::max(highZ, z);
    }
    if (line.empty())
        return {Image{1, 1, {0, 0, 0, 255}}};
    RubberLine out;
    out.side = std::max(highX - lowX, highZ - lowZ) + 2.0 * margin;
    out.x = (lowX + highX) / 2.0 - out.side / 2.0;
    out.z = (lowZ + highZ) / 2.0 - out.side / 2.0;
    const double scale = side / out.side;
    QPolygonF points;
    for (const auto& [x, z] : line)
        points << QPointF((x - out.x) * scale, (z - out.z) * scale);
    QPainterPath path;
    path.addPolygon(points);
    path.closeSubpath();
    QImage picture = canvas(side, side, Qt::black);
    QPainter painter(&picture);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setBrush(Qt::NoBrush);
    // One over the other they get darker towards the middle
    for (const auto& [width, alpha] :
         {std::pair{core * 2.05, 0.28}, std::pair{core * 1.4, 0.5}, std::pair{core, 0.9}}) {
        painter.setPen(QPen(withAlpha(QColor(255, 0, 0), alpha), width * scale, Qt::SolidLine, Qt::RoundCap,
                            Qt::RoundJoin));
        painter.drawPath(path);
    }
    paintPuddles(painter, track, scale,
                 [&](double x, double z) { return QPointF((x - out.x) * scale, (z - out.z) * scale); });
    painter.end();
    out.picture = toImage(picture);
    return out;
}

} // namespace lcd
