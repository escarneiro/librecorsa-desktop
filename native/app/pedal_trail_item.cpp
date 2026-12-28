#include "app/pedal_trail_item.hpp"

#include "app/hud_model.hpp"

#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <cmath>

namespace lcd {

namespace {

using Point = hud::PedalTrail::Point;
using Sample = hud::PedalTrail::Sample;

} // namespace

PedalTrailItem::PedalTrailItem(QQuickItem* parent) : QQuickPaintedItem(parent) {
    setAntialiasing(true);
}

QObject* PedalTrailItem::model() const {
    return model_;
}

void PedalTrailItem::setModel(QObject* model) {
    auto* hud = qobject_cast<HudModel*>(model);
    if (hud == model_)
        return;
    if (model_)
        disconnect(&model_->otherModel(), nullptr, this, nullptr);
    model_ = hud;
    if (model_)
        connect(&model_->otherModel(), &HudOthers::trailChanged, this, [this] {
            if (isVisible())
                update();
        });
    emit modelChanged();
    update();
}

void PedalTrailItem::setDetail(qreal detail) {
    if (detail == detail_ || !(detail > 0.0))
        return;
    detail_ = detail;
    resize();
    emit detailChanged();
}

void PedalTrailItem::geometryChange(const QRectF& now, const QRectF& before) {
    QQuickPaintedItem::geometryChange(now, before);
    resize();
}

void PedalTrailItem::resize() {
    setTextureSize(
        {static_cast<int>(std::ceil(width() * detail_)), static_cast<int>(std::ceil(height() * detail_))});
    update();
}

void PedalTrailItem::paint(QPainter* painter) {
    painter->setRenderHint(QPainter::Antialiasing);
    if (filled_)
        paintFilled(painter);
    else
        paintLines(painter);
}

void PedalTrailItem::paintLines(QPainter* painter) const {
    constexpr double kPad = 3.0;
    constexpr double kSpan = 5000.0;
    const double w = width();
    const double h = height();
    const auto y = [h](double v) { return h - kPad - std::clamp(v, 0.0, 1.0) * (h - 2.0 * kPad); };
    QPen dashes(QColor(102, 102, 102, 140), 1.0, Qt::SolidLine, Qt::FlatCap);
    dashes.setDashPattern({3.0, 3.0});
    painter->setPen(dashes);
    for (const double level : {0.25, 0.5, 0.75}) {
        const double at = std::round(y(level)) + 0.5;
        painter->drawLine(QPointF(0.0, at), QPointF(w, at));
    }
    if (!model_)
        return;
    const double now = model_->otherModel().trailNow();
    std::vector<Point> points = model_->otherModel().trail().last(now, kSpan);
    if (points.empty())
        return;
    // From the left edge on, before the graph is full
    points.insert(points.begin(), {now - kSpan, points.front().sample});
    const auto x = [&](const Point& p) { return (p.at - (now - kSpan)) / kSpan * w; };
    const auto line = [&](double Sample::* of, const QColor& colour, double wide) {
        QPainterPath path;
        for (std::size_t i = 0; i < points.size(); i++) {
            const QPointF at(x(points[i]), y(points[i].sample.*of));
            if (i == 0)
                path.moveTo(at);
            else
                path.lineTo(at);
        }
        painter->strokePath(path, QPen(colour, wide, Qt::SolidLine, Qt::FlatCap, Qt::RoundJoin));
    };
    // Only where wheels lock or spin, over the pedal's own
    const auto marked = [&](double Sample::* when, double Sample::* of, const QColor& colour) {
        QPainterPath path;
        bool open = false;
        for (const Point& point : points) {
            const QPointF at(x(point), y(point.sample.*of));
            if (point.sample.*when > 0.05) {
                if (open)
                    path.lineTo(at);
                else
                    path.moveTo(at);
                open = true;
            } else {
                open = false;
            }
        }
        painter->strokePath(path, QPen(colour, 3.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    };
    line(&Sample::force, QColor(0x88, 0x88, 0x88), 1.2);
    line(&Sample::clutch, QColor(0x00, 0xc2, 0xf2), 1.4);
    line(&Sample::throttleOut, QColor(0x77, 0xff, 0x00), 1.8);
    line(&Sample::brakeOut, QColor(0xff, 0x22, 0x00), 1.8);
    marked(&Sample::spin, &Sample::throttleOut, QColor(0xff, 0x00, 0xff));
    marked(&Sample::lock, &Sample::brakeOut, QColor(0xff, 0xff, 0x00));
}

void PedalTrailItem::paintFilled(QPainter* painter) const {
    constexpr double kSpan = 3000.0;
    if (!model_)
        return;
    const double w = width();
    const double h = height();
    const double now = model_->otherModel().trailNow();
    const std::vector<Point> points = model_->otherModel().trail().last(now, kSpan);
    if (points.empty())
        return;
    const double bottom = h - 1.0;
    const auto x = [&](const Point& p) { return std::max(0.0, (p.at - (now - kSpan)) / kSpan * w); };
    const auto area = [&](double Sample::* of, const QColor& colour) {
        const auto y = [&](const Point& p) {
            return bottom - std::clamp(p.sample.*of, 0.0, 1.0) * (h - 4.0);
        };
        // The value holds until the next one, as the pedal did
        QPainterPath line(QPointF(x(points.front()), y(points.front())));
        for (std::size_t i = 1; i < points.size(); i++) {
            line.lineTo(x(points[i]), y(points[i - 1]));
            line.lineTo(x(points[i]), y(points[i]));
        }
        QPainterPath under = line;
        under.lineTo(w, bottom);
        under.lineTo(x(points.front()), bottom);
        under.closeSubpath();
        QColor pale = colour;
        pale.setAlphaF(0.3F);
        painter->fillPath(under, pale);
        painter->strokePath(line, QPen(colour, 2.0, Qt::SolidLine, Qt::FlatCap, Qt::RoundJoin));
    };
    area(&Sample::brake, HudModel::colour(hud::Tone::Loss));
    area(&Sample::throttle, HudModel::colour(hud::Tone::Gain));
}

} // namespace lcd
