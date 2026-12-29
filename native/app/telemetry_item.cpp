#include "app/telemetry_item.hpp"

#include "app/telemetry_model.hpp"

#include <QPainter>
#include <QPolygonF>

namespace lcd {

namespace {

QPolygonF scaled(const std::vector<hud::TelemetryPoint>& points, double x, double y) {
    QPolygonF out;
    out.reserve(static_cast<qsizetype>(points.size()));
    for (const hud::TelemetryPoint& p : points)
        out.append({p.x * x, p.y * y});
    return out;
}

/// @param dash its length and its gap's (px), 0 for a whole line
QPen penOf(const QColor& colour, double width, double dash = 0.0, double gap = 0.0) {
    QPen pen(colour, width, Qt::SolidLine, Qt::FlatCap, Qt::RoundJoin);
    // In widths of the pen
    if (dash > 0.0)
        pen.setDashPattern({dash / width, gap / width});
    return pen;
}

} // namespace

TelemetryItem::TelemetryItem(QQuickItem* parent) : QQuickPaintedItem(parent) {
    setAntialiasing(true);
    connect(this, &TelemetryItem::changed, this, [this] { update(); });
}

QObject* TelemetryItem::model() const {
    return model_;
}

void TelemetryItem::setModel(QObject* model) {
    auto* telemetry = qobject_cast<TelemetryModel*>(model);
    if (telemetry == model_)
        return;
    if (model_)
        disconnect(model_, nullptr, this, nullptr);
    model_ = telemetry;
    if (model_)
        connect(model_, &TelemetryModel::changed, this, [this] { update(); });
    emit changed();
}

QColor TelemetryItem::ink(const std::string& name, double opacity) const {
    auto out = inks_.value(QString::fromStdString(name)).value<QColor>();
    out.setAlphaF(static_cast<float>(opacity));
    return out;
}

void TelemetryItem::paint(QPainter* painter) {
    if (!model_ || !model_->drawing())
        return;
    const hud::TelemetryPage& page = *model_->drawing();
    painter->setRenderHint(QPainter::Antialiasing);
    painter->setBrush(Qt::NoBrush);
    if (channel_ < 0) {
        const double scale = width() / hud::TelemetryMap::kWidth;
        painter->setPen(penOf(ink("slate", 0.45), 2.5 * scale, 4.0 * scale, 3.0 * scale));
        painter->drawPolyline(scaled(page.map.lines[0], scale, scale));
        const QPolygonF line = scaled(page.map.lines[1], scale, scale);
        for (std::size_t i = 0; i < page.map.inks.size(); i++) {
            QPen pen(ink(page.map.inks[i]), 3.0 * scale, Qt::SolidLine, Qt::RoundCap);
            painter->setPen(pen);
            const auto at = static_cast<qsizetype>(i);
            painter->drawLine(line[at], line[at + 1]);
        }
        return;
    }
    using Channel = hud::TelemetryChannel;
    const auto place = static_cast<std::size_t>(channel_);
    if (place >= page.channels.size())
        return;
    const Channel& channel = page.channels[place];
    const double x = width() / Channel::kWidth;
    const double y = height() / Channel::kHeight;
    const auto across = [&](double at) {
        painter->drawLine(QPointF(Channel::kLeft * x, at * y), QPointF(Channel::kRight * x, at * y));
    };
    painter->setPen(penOf(ink("line", 0.55), 1.0));
    for (const Channel::Tick& tick : channel.ticks)
        across(tick.y);
    painter->setPen(penOf(ink("slate", 0.35), 1.0));
    for (const double split : page.splits)
        painter->drawLine(QPointF(split * x, Channel::kTop * y), QPointF(split * x, Channel::kBottom * y));
    if (channel.zero) {
        painter->setPen(penOf(ink("slate", 0.45), 1.0));
        across(*channel.zero);
    }
    painter->setPen(penOf(ink(channel.inks[0], 0.92), 1.6, 6.0, 4.0));
    painter->drawPolyline(scaled(channel.lines[0], x, y));
    painter->setPen(penOf(ink(channel.inks[1], 0.95), 1.6));
    painter->drawPolyline(scaled(channel.lines[1], x, y));
}

} // namespace lcd
