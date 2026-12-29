#include "app/replay_trace_item.hpp"

#include "app/replay_model.hpp"

#include <QPainter>
#include <QPolygonF>

#include <algorithm>

namespace lcd {

ReplayTraceItem::ReplayTraceItem(QQuickItem* parent) : QQuickPaintedItem(parent) {
    setAntialiasing(true);
    connect(this, &ReplayTraceItem::inksChanged, this, [this] { update(); });
}

QObject* ReplayTraceItem::model() const {
    return model_;
}

void ReplayTraceItem::setModel(QObject* model) {
    auto* replay = qobject_cast<ReplayModel*>(model);
    if (replay == model_)
        return;
    if (model_)
        disconnect(model_, nullptr, this, nullptr);
    model_ = replay;
    if (model_)
        connect(model_, &ReplayModel::changed, this, [this] {
            if (isVisible())
                update();
        });
    emit modelChanged();
    update();
}

void ReplayTraceItem::paint(QPainter* painter) {
    // The web's drawing: the pedals' band above the steering's
    constexpr double kHeight = 46.0;
    constexpr double kPedals = 28.0;
    constexpr double kMiddle = (kPedals + 2.0 + kHeight - 1.0) / 2.0;
    constexpr double kHalf = (kHeight - 1.0 - (kPedals + 2.0)) / 2.0;
    const double w = width();
    const double scale = height() / kHeight;
    painter->setRenderHint(QPainter::Antialiasing);
    painter->fillRect(QRectF(0.0, 0.0, w, height()), QColor(255, 255, 255, 10));
    QPen rule(QColor(255, 255, 255, 26), 1.0);
    painter->setPen(rule);
    painter->drawLine(QPointF(0.0, (kPedals + 1.0) * scale), QPointF(w, (kPedals + 1.0) * scale));
    rule.setDashPattern({2.0, 3.0});
    painter->setPen(rule);
    painter->drawLine(QPointF(0.0, kMiddle * scale), QPointF(w, kMiddle * scale));
    if (!model_)
        return;
    const std::vector<Replay::Inputs> inputs = model_->inputs();
    if (inputs.size() < 2)
        return;
    const auto line = [&](const QColor& colour, double wide, const auto& yOf) {
        QPolygonF points;
        points.reserve(static_cast<qsizetype>(inputs.size()));
        for (const Replay::Inputs& at : inputs)
            points.append(
                {w - std::min(at.age, ReplayModel::kTrace) / ReplayModel::kTrace * w, yOf(at) * scale});
        painter->setPen(QPen(colour, wide, Qt::SolidLine, Qt::FlatCap, Qt::RoundJoin));
        painter->drawPolyline(points);
    };
    const auto pedal = [](double v) { return kPedals - 1.0 - std::clamp(v, 0.0, 1.0) * (kPedals - 2.0); };
    line(throttle_, 1.5, [&](const Replay::Inputs& at) { return pedal(at.throttle); });
    line(brake_, 1.5, [&](const Replay::Inputs& at) { return pedal(at.brake); });
    line(steering_, 1.25,
         [&](const Replay::Inputs& at) { return kMiddle - std::clamp(at.steering, -1.0, 1.0) * kHalf; });
}

} // namespace lcd
