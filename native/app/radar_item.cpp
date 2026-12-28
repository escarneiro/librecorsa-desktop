#include "app/radar_item.hpp"

#include "app/hud_model.hpp"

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
            // The last cars stay while it fades
            if (isVisible() && model_ && !model_->radar().cars.empty())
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

void RadarItem::paint(QPainter* painter) {
    if (!model_)
        return;
    const hud::Radar& radar = model_->radar();
    if (close_) {
        paintClose(painter, radar);
        return;
    }
    constexpr double range = hud::Radar::kRange;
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
            painter->setPen(QPen(faded(chalk, opacity), 0.25));
            painter->drawEllipse(QPointF(0.0, 0.0), range * radius, range * radius);
        }
    }
    const double reach = bare_ ? range * 0.76 : range;
    painter->setPen(QPen(faded(chalk, bare_ ? 0.14 : 0.06), bare_ ? 0.16 : 0.25, Qt::SolidLine, Qt::FlatCap));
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
                                 car.overlap == 2 ? 2.1 : 1.6, Qt::SolidLine, Qt::RoundCap));
        painter->drawArc(QRectF(-arc.radius, -arc.radius, 2.0 * arc.radius, 2.0 * arc.radius),
                         static_cast<int>(std::lround(arc.from * kDegrees * 16.0)),
                         static_cast<int>(std::lround((arc.to - arc.from) * kDegrees * 16.0)));
    }
    for (const hud::Radar::Car& car : radar.cars) {
        const QColor ink = car.overlap > 0 && !bare_ ? warning(car) : model_->radarColour(car.blip.car);
        painter->save();
        painter->translate(car.blip.x, -car.blip.z);
        painter->rotate(car.blip.yaw * kDegrees);
        painter->setPen(QPen(faded(kVoid, std::max(0.35, car.opacity)), 0.35));
        painter->setBrush(faded(ink, std::max(0.25, car.opacity)));
        painter->drawRoundedRect(carBox(), 0.6, 0.6);
        painter->restore();
    }
    painter->setPen(QPen(kVoid, 0.35));
    painter->setBrush(kVolt);
    painter->drawRoundedRect(carBox(), 0.6, 0.6);
}

} // namespace lcd
