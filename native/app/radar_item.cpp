#include "app/radar_item.hpp"

#include "app/hud_model.hpp"

#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <optional>

namespace lcd {

namespace {

constexpr double kDegrees = 180.0 / std::numbers::pi;

QColor faded(QColor colour, double opacity) {
    colour.setAlphaF(static_cast<float>(std::clamp(opacity, 0.0, 1.0)));
    return colour;
}

const QColor kVoid(0x08, 0x09, 0x0d);
const QColor kFog(0xc5, 0xcb, 0xd8);
const QColor kVolt(0xcc, 0xff, 0x00);

QRectF carBox() {
    return {-hud::Radar::kCarWidth / 2.0, -hud::Radar::kCarLength / 2.0, hud::Radar::kCarWidth,
            hud::Radar::kCarLength};
}

} // namespace

RadarItem::RadarItem(QQuickItem* parent) : QQuickPaintedItem(parent) {
    setAntialiasing(true);
}

QObject* RadarItem::model() const {
    return model_;
}

void RadarItem::setModel(QObject* model) {
    auto* hud = qobject_cast<HudModel*>(model);
    if (hud == model_)
        return;
    if (model_)
        disconnect(model_, nullptr, this, nullptr);
    model_ = hud;
    if (model_)
        connect(model_, &HudModel::radarChanged, this, [this] {
            // The last cars stay while it fades; the in-car menu's doesn't
            if (isVisible() && model_ && (range_ < hud::Radar::kRange || !model_->radar().cars.empty()))
                update();
        });
    emit modelChanged();
    update();
}

void RadarItem::setDetail(qreal detail) {
    if (detail == detail_ || !(detail > 0.0))
        return;
    detail_ = detail;
    resize();
    emit detailChanged();
}

void RadarItem::geometryChange(const QRectF& now, const QRectF& before) {
    QQuickPaintedItem::geometryChange(now, before);
    resize();
}

void RadarItem::resize() {
    setTextureSize(
        {static_cast<int>(std::ceil(width() * detail_)), static_cast<int>(std::ceil(height() * detail_))});
    update();
}

void RadarItem::paintClose(QPainter* painter, const hud::Radar& radar) const {
    constexpr double range = hud::kBesideRange;
    painter->setRenderHint(QPainter::Antialiasing);
    painter->translate(width() / 2.0, height() / 2.0);
    painter->scale(width() / (2.0 * range), height() / (2.0 * range));
    QRadialGradient ground(QPointF(0.0, 0.0), range);
    ground.setColorAt(0.0, faded(kVoid, 0.8));
    ground.setColorAt(0.72, faded(kVoid, 0.62));
    ground.setColorAt(1.0, faded(kVoid, 0.0));
    painter->setPen(Qt::NoPen);
    painter->setBrush(ground);
    painter->drawEllipse(QPointF(0.0, 0.0), range, range);
    constexpr double reach = range * 0.76;
    painter->setPen(QPen(faded(HudModel::colour(hud::Tone::Chalk), 0.14), 0.15, Qt::SolidLine, Qt::FlatCap));
    painter->drawLine(QPointF(0.0, -reach), QPointF(0.0, reach));
    painter->drawLine(QPointF(-reach, 0.0), QPointF(reach, 0.0));

    QPainterPath disc;
    disc.addEllipse(QPointF(0.0, 0.0), range * 0.94, range * 0.94);
    painter->setClipPath(disc);
    for (const hud::Radar::Car& car : radar.cars) {
        if (!hud::besideRange(car.blip))
            continue;
        painter->save();
        painter->translate(car.blip.x, -car.blip.z);
        painter->rotate(car.blip.yaw * kDegrees);
        painter->setPen(QPen(kVoid, 0.22));
        painter->setBrush(faded(model_->radarColour(car.blip.car), std::max(0.3, car.opacity)));
        painter->drawRect(carBox());
        painter->restore();
    }
    painter->setPen(Qt::NoPen);
    painter->setBrush(kVolt);
    painter->drawRect(carBox());
    for (const std::optional<std::size_t>& side : {radar.left, radar.right}) {
        if (!side || !hud::besideRange(radar.cars[*side].blip))
            continue;
        const hud::Radar::Car& car = radar.cars[*side];
        const double x = car.side * (hud::Radar::kCarWidth / 2.0 + 0.3);
        const double y = hud::Radar::kCarLength / 2.0 + 0.5;
        painter->setPen(QPen(HudModel::colour(car.overlap == 2 ? hud::Tone::Loss : hud::Tone::Caution), 0.6,
                             Qt::SolidLine, Qt::FlatCap));
        painter->drawLine(QPointF(x, -y), QPointF(x, y));
    }
}

void RadarItem::paintZones(QPainter* painter, const hud::Radar& radar) const {
    // m across and along, from the middle
    constexpr double across = 8.0;
    constexpr double along = 11.0;
    constexpr double inner = hud::Radar::kCarWidth / 2.0 + 0.35;
    constexpr double outer = 6.5;
    constexpr double half = hud::Radar::kCarLength;
    constexpr double edge = 0.35;
    painter->setRenderHint(QPainter::Antialiasing);
    painter->translate(width() / 2.0, height() / 2.0);
    painter->scale(width() / (2.0 * across), height() / (2.0 * along));
    painter->fillRect(QRectF(-across, -along, 2.0 * across, 2.0 * along), faded(kVoid, 0.42));
    const QColor chalk = HudModel::colour(hud::Tone::Chalk);
    painter->setPen(QPen(faded(chalk, 0.22), 0.18, Qt::SolidLine, Qt::FlatCap, Qt::MiterJoin));
    for (const double x : {-1.0, 1.0})
        for (const double y : {-1.0, 1.0}) {
            const QPointF corner[]{{x * across * 0.92, y * (along * 0.92 - 1.8)},
                                   {x * across * 0.92, y * along * 0.92},
                                   {x * (across * 0.92 - 1.8), y * along * 0.92}};
            painter->drawPolyline(corner, 3);
        }
    painter->setPen(QPen(faded(chalk, 0.08), 0.18, Qt::SolidLine, Qt::FlatCap));
    painter->drawLine(QPointF(0.0, -along * 0.8), QPointF(0.0, along * 0.8));
    painter->drawLine(QPointF(-outer, 0.0), QPointF(outer, 0.0));

    const auto warning = [](int overlap) {
        return overlap == 2   ? HudModel::colour(hud::Tone::Loss)
               : overlap == 1 ? HudModel::colour(hud::Tone::Caution)
                              : kFog;
    };
    for (const std::optional<std::size_t>& side : {radar.left, radar.right}) {
        if (!side)
            continue;
        const hud::Radar::Car& car = radar.cars[*side];
        const bool full = car.overlap == 2;
        const QColor colour = warning(full ? 2 : 1);
        const double from = car.side < 0 ? -outer : inner;
        const double y = std::clamp(-car.blip.z, -half, half);
        painter->fillRect(QRectF(from, -half, outer - inner, 2.0 * half), faded(colour, full ? 0.34 : 0.2));
        painter->fillRect(QRectF(from, y - half / 2.0, outer - inner, half), faded(colour, full ? 0.5 : 0.3));
        painter->fillRect(QRectF(car.side < 0 ? -inner - edge : inner, -half, edge, 2.0 * half), colour);
    }
    painter->setClipRect(QRectF(-across, -along, 2.0 * across, 2.0 * along));
    painter->setPen(QPen(kVoid, 0.3));
    for (const hud::Radar::Car& car : radar.cars) {
        painter->save();
        painter->translate(car.blip.x, -car.blip.z);
        painter->rotate(car.blip.yaw * kDegrees);
        painter->setBrush(faded(warning(car.overlap), std::max(0.35, car.opacity)));
        painter->drawRect(carBox());
        painter->restore();
    }
    painter->setBrush(kVolt);
    painter->drawRect(carBox());
    // Its nose
    painter->fillRect(QRectF(-hud::Radar::kCarWidth / 2.0 + 0.3, -hud::Radar::kCarLength / 2.0 + 0.5,
                             hud::Radar::kCarWidth - 0.6, 0.5),
                      faded(kVoid, 0.55));
}

void RadarItem::paintTiny(QPainter* painter, const hud::Radar& radar) const {
    constexpr double range = hud::Radar::kRange;
    constexpr double wide = 5.2;
    const QColor grid(0x88, 0x88, 0x88);
    const QColor black(0, 0, 0);
    const auto warning = [](int overlap) {
        return overlap == 2 ? QColor(0xff, 0x66, 0x00) : QColor(0xff, 0xff, 0x00);
    };
    painter->setRenderHint(QPainter::Antialiasing);
    painter->translate(width() / 2.0, height() / 2.0);
    painter->scale(width() / (2.0 * range), height() / (2.0 * range));
    QPainterPath disc;
    disc.addEllipse(QPointF(0.0, 0.0), range, range);
    painter->setClipPath(disc);
    painter->fillPath(disc, faded(QColor(34, 34, 34), 0.52));

    constexpr double kLine = 0.32;
    struct Ring {
        double radius, opacity, dash;
    };
    for (const auto& [radius, opacity, dash] :
         {Ring{6.0, 0.45, 1.4}, Ring{12.0, 0.35, 1.8}, Ring{19.0, 0.28, 2.2}}) {
        QPen pen(faded(grid, opacity), kLine, Qt::SolidLine, Qt::FlatCap);
        pen.setDashPattern({dash / kLine, dash / kLine});
        painter->setPen(pen);
        painter->drawEllipse(QPointF(0.0, 0.0), radius, radius);
    }
    painter->setPen(QPen(faded(grid, 0.28), 0.25));
    painter->drawLine(QPointF(0.0, -range), QPointF(0.0, range));
    painter->drawLine(QPointF(-range, 0.0), QPointF(range, 0.0));
    painter->setPen(QPen(faded(grid, 0.18), 0.22));
    painter->drawLine(QPointF(-15.0, -15.0), QPointF(15.0, 15.0));
    painter->drawLine(QPointF(-15.0, 15.0), QPointF(15.0, -15.0));

    // Beside the car the ground lights up, the more the nearer
    for (const std::optional<std::size_t>& side : {radar.left, radar.right}) {
        if (!side)
            continue;
        const hud::Radar::Car& car = radar.cars[*side];
        const bool left = car.side < 0;
        const double x = left ? std::max(-range, car.blip.x - wide) : std::min(range - wide, car.blip.x);
        const double opacity = 0.78 * std::max(0.5, car.opacity);
        QLinearGradient light(x, 0.0, x + wide, 0.0);
        light.setColorAt(left ? 1.0 : 0.0, faded(warning(car.overlap), opacity));
        light.setColorAt(left ? 0.0 : 1.0, faded(warning(car.overlap), 0.0));
        painter->fillRect(QRectF(x, -range, wide, 2.0 * range), light);
    }
    for (const hud::Radar::Car& car : radar.cars) {
        painter->save();
        painter->translate(car.blip.x, -car.blip.z);
        painter->rotate(car.blip.yaw * kDegrees);
        painter->setPen(QPen(faded(black, 0.7), 0.32));
        painter->setBrush(
            faded(car.overlap > 0 ? warning(car.overlap) : QColor(Qt::white), std::max(0.35, car.opacity)));
        painter->drawRoundedRect(carBox(), 0.45, 0.45);
        painter->restore();
    }
    painter->setPen(QPen(faded(black, 0.8), 0.36));
    painter->setBrush(QColor(0xff, 0x44, 0x22));
    painter->drawRoundedRect(carBox(), 0.45, 0.45);
}

void RadarItem::paintPanel(QPainter* painter, const hud::Radar& radar) const {
    constexpr double range = hud::Radar::kRange;
    struct Look {
        QColor player, rim;
        // The rings' lines, 8 and 16 m out, and the cross's
        QColor near, far, cross;
        double line = 0.35;
        double leastOpacity = 0.35;
        double corners = 0.0;
        // On a side with a car: a bar so wide, or an arc
        double bar = 0.0;
        QColor whole, part;
        double leastWarning = 0.6;
    };
    const QColor loss = HudModel::colour(hud::Tone::Loss);
    const QColor caution = HudModel::colour(hud::Tone::Caution);
    const bool disc = guise_ == QLatin1String("irdashies");
    const bool square = guise_ == QLatin1String("racevision");
    const bool blocks = guise_ == QLatin1String("blocks");
    const QColor slate(0x94, 0xa3, 0xb8);
    const QColor grey(0x84, 0x84, 0x84);
    const QColor bronze(0x33, 0x25, 0x19);
    const QColor yellow(0xff, 0xd9, 0x59);
    const QColor white(Qt::white);
    const QColor black(Qt::black);
    const Look look = disc     ? Look{.player = QColor(0xfc, 0xd3, 0x4d),
                                      .rim = QColor(15, 23, 42, 224),
                                      .near = faded(slate, 0.28),
                                      .far = faded(slate, 0.18),
                                      .cross = faded(slate, 0.14),
                                      .line = 0.3,
                                      .leastOpacity = 0.3,
                                      .corners = 0.5,
                                      .whole = loss,
                                      .part = caution}
                      : square ? Look{.player = yellow,
                                      .rim = black,
                                      .near = faded(grey, 0.35),
                                      .far = faded(grey, 0.2),
                                      .cross = faded(grey, 0.18),
                                      .line = 0.3,
                                      .bar = 4.0,
                                      .whole = loss,
                                      .part = yellow}
                      : blocks ? Look{.player = QColor(0x05, 0xa6, 0x66),
                                      .rim = black,
                                      .near = faded(white, 0.18),
                                      .far = faded(white, 0.12),
                                      .cross = faded(white, 0.12),
                                      .bar = 6.0,
                                      .whole = QColor(0xd9, 0x33, 0x33),
                                      .part = QColor(0xff, 0xff, 0x00),
                                      .leastWarning = 0.65}
                               : Look{.player = QColor(0xff, 0xc4, 0x6b),
                                      .rim = QColor(0x0b, 0x09, 0x07),
                                      .near = bronze,
                                      .far = bronze,
                                      .cross = bronze,
                                      .whole = loss,
                                      .part = caution,
                                      .leastWarning = 0.65};
    const auto warning = [&](const hud::Radar::Car& car) { return car.overlap == 2 ? loss : caution; };
    painter->setRenderHint(QPainter::Antialiasing);
    const QRectF whole(0.0, 0.0, width(), height());
    if (square) {
        painter->fillRect(whole, QColor(0, 0, 0, 204));
        painter->setPen(QPen(QColor(255, 255, 255, 51), 1.0));
        painter->setBrush(Qt::NoBrush);
        painter->drawRect(whole.adjusted(0.5, 0.5, -0.5, -0.5));
    } else if (blocks) {
        painter->fillRect(whole, QColor(0, 0, 0, 128));
    } else if (disc) {
        painter->setPen(QPen(QColor(255, 255, 255, 26), 1.0));
        painter->setBrush(QColor(30, 41, 59, 230));
        painter->drawEllipse(whole.adjusted(0.5, 0.5, -0.5, -0.5));
        QPainterPath inside;
        inside.addEllipse(whole);
        painter->setClipPath(inside);
    }
    if (look.bar > 0.0)
        for (const std::optional<std::size_t>& side : {radar.left, radar.right}) {
            if (!side)
                continue;
            const hud::Radar::Car& car = radar.cars[*side];
            // RaceVision's keeps clear of its border
            const double in = square ? 1.0 : 0.0;
            const double end = square ? 9.0 : 0.0;
            painter->fillRect(
                QRectF(car.side < 0 ? in : width() - in - look.bar, end, look.bar, height() - 2.0 * end),
                faded(car.overlap == 2 ? look.whole : look.part, std::max(look.leastWarning, car.opacity)));
        }
    painter->translate(width() / 2.0, height() / 2.0);
    painter->scale(width() / (2.0 * range), height() / (2.0 * range));
    painter->setBrush(Qt::NoBrush);
    painter->setPen(QPen(look.near, look.line));
    painter->drawEllipse(QPointF(0.0, 0.0), 8.0, 8.0);
    painter->setPen(QPen(look.far, look.line));
    painter->drawEllipse(QPointF(0.0, 0.0), 16.0, 16.0);
    painter->setPen(QPen(look.cross, 0.25));
    painter->drawLine(QPointF(0.0, -range), QPointF(0.0, range));
    painter->drawLine(QPointF(-range, 0.0), QPointF(range, 0.0));
    if (look.bar <= 0.0)
        for (const std::optional<std::size_t>& side : {radar.left, radar.right}) {
            if (!side)
                continue;
            const hud::Radar::Car& car = radar.cars[*side];
            const hud::RadarArc arc = hud::radarArc(car);
            painter->setPen(QPen(faded(warning(car), std::max(look.leastWarning, car.opacity)),
                                 car.overlap == 2 ? 2.1 : 1.5, Qt::SolidLine, Qt::RoundCap));
            painter->drawArc(QRectF(-arc.radius, -arc.radius, 2.0 * arc.radius, 2.0 * arc.radius),
                             static_cast<int>(std::lround(arc.from * kDegrees * 16.0)),
                             static_cast<int>(std::lround((arc.to - arc.from) * kDegrees * 16.0)));
        }
    for (const hud::Radar::Car& car : radar.cars) {
        painter->save();
        painter->translate(car.blip.x, -car.blip.z);
        painter->rotate(car.blip.yaw * kDegrees);
        painter->setPen(QPen(look.rim, disc ? 0.3 : 0.35));
        painter->setBrush(faded(car.overlap > 0 ? warning(car) : model_->radarColour(car.blip.car),
                                std::max(look.leastOpacity, car.opacity)));
        painter->drawRoundedRect(carBox(), look.corners, look.corners);
        painter->restore();
    }
    painter->setPen(QPen(look.rim, 0.35));
    painter->setBrush(look.player);
    painter->drawRoundedRect(carBox(), look.corners, look.corners);
}

void RadarItem::paint(QPainter* painter) {
    if (!model_)
        return;
    const hud::Radar& radar = model_->radar();
    if (close_) {
        paintClose(painter, radar);
        return;
    }
    if (zones_) {
        paintZones(painter, radar);
        return;
    }
    if (guise_ == QLatin1String("tinypedal")) {
        paintTiny(painter, radar);
        return;
    }
    if (!guise_.isEmpty()) {
        paintPanel(painter, radar);
        return;
    }
    const double range = range_;
    // The lines stay as thin when it looks less far
    const double u = range / hud::Radar::kRange;
    painter->setRenderHint(QPainter::Antialiasing);
    // From here on in metres, the player's car in the middle
    painter->translate(width() / 2.0, height() / 2.0);
    painter->scale(width() / (2.0 * range), height() / (2.0 * range));

    QRadialGradient ground(QPointF(0.0, 0.0), range);
    ground.setColorAt(0.0, faded(kVoid, bare_ ? 0.78 : 0.58));
    if (bare_)
        ground.setColorAt(0.75, faded(kVoid, 0.6));
    ground.setColorAt(1.0, faded(kVoid, 0.0));
    painter->setPen(Qt::NoPen);
    painter->setBrush(ground);
    painter->drawEllipse(QPointF(0.0, 0.0), range, range);

    const QColor chalk = HudModel::colour(hud::Tone::Chalk);
    painter->setBrush(Qt::NoBrush);
    if (!bare_) {
        for (const auto& [radius, opacity] : {std::pair{0.32, 0.14}, std::pair{0.64, 0.08}}) {
            painter->setPen(QPen(faded(chalk, opacity), 0.25 * u));
            painter->drawEllipse(QPointF(0.0, 0.0), range * radius, range * radius);
        }
    }
    const double reach = bare_ ? range * 0.76 : range;
    painter->setPen(
        QPen(faded(chalk, bare_ ? 0.14 : 0.06), bare_ ? 0.16 : 0.25 * u, Qt::SolidLine, Qt::FlatCap));
    painter->drawLine(QPointF(0.0, -reach), QPointF(0.0, reach));
    painter->drawLine(QPointF(-reach, 0.0), QPointF(reach, 0.0));

    const auto warning = [](const hud::Radar::Car& car) {
        return HudModel::colour(car.overlap == 2 ? hud::Tone::Loss : hud::Tone::Caution);
    };
    for (const std::optional<std::size_t>& side : {radar.left, radar.right}) {
        if (!side)
            continue;
        const hud::Radar::Car& car = radar.cars[*side];
        const hud::RadarArc arc = bare_ ? hud::farRadarArc(car) : hud::radarArc(car);
        if (bare_)
            painter->setPen(QPen(warning(car), car.overlap == 2 ? 1.0 : 0.75, Qt::SolidLine, Qt::FlatCap));
        else
            painter->setPen(QPen(faded(warning(car), std::max(0.55, car.opacity)),
                                 (car.overlap == 2 ? 2.1 : 1.6) * u, Qt::SolidLine, Qt::RoundCap));
        painter->drawArc(QRectF(-arc.radius, -arc.radius, 2.0 * arc.radius, 2.0 * arc.radius),
                         static_cast<int>(std::lround(arc.from * kDegrees * 16.0)),
                         static_cast<int>(std::lround((arc.to - arc.from) * kDegrees * 16.0)));
    }
    for (const hud::Radar::Car& car : radar.cars) {
        const QColor ink = car.overlap > 0 && !bare_ ? warning(car) : model_->radarColour(car.blip.car);
        painter->save();
        painter->translate(car.blip.x, -car.blip.z);
        painter->rotate(car.blip.yaw * kDegrees);
        painter->setPen(QPen(faded(kVoid, std::max(0.35, car.opacity)), 0.35 * u));
        painter->setBrush(faded(ink, std::max(0.25, car.opacity)));
        painter->drawRoundedRect(carBox(), 0.6, 0.6);
        painter->restore();
    }
    painter->setPen(QPen(kVoid, 0.35 * u));
    painter->setBrush(kVolt);
    painter->drawRoundedRect(carBox(), 0.6, 0.6);
}

} // namespace lcd
