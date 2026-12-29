#include "app/input_trace_item.hpp"

#include "app/hud_model.hpp"

#include <QPainter>
#include <QPainterPath>

#include <cmath>

namespace lcd {

namespace {

QColor inkOf(hud::TraceInk ink) {
    switch (ink) {
    case hud::TraceInk::Throttle:
        return HudModel::colour(hud::Tone::Gain);
    case hud::TraceInk::Brake:
        return HudModel::colour(hud::Tone::Loss);
    case hud::TraceInk::Cut:
        return HudModel::colour(hud::Tone::Caution);
    case hud::TraceInk::Steering:
        break;
    }
    return HudModel::colour(hud::Tone::Shift);
}

} // namespace

InputTraceItem::InputTraceItem(QQuickItem* parent) : QQuickPaintedItem(parent) {
    setAntialiasing(true);
}

QObject* InputTraceItem::model() const {
    return model_;
}

void InputTraceItem::setModel(QObject* model) {
    auto* hud = qobject_cast<HudModel*>(model);
    if (hud == model_)
        return;
    if (model_)
        disconnect(model_, nullptr, this, nullptr);
    model_ = hud;
    if (model_)
        connect(model_, &HudModel::inputsChanged, this, [this] {
            if (isVisible())
                update();
        });
    emit modelChanged();
    update();
}

void InputTraceItem::setDetail(qreal detail) {
    if (detail == detail_ || !(detail > 0.0))
        return;
    detail_ = detail;
    resize();
    emit detailChanged();
}

void InputTraceItem::geometryChange(const QRectF& now, const QRectF& before) {
    QQuickPaintedItem::geometryChange(now, before);
    resize();
}

void InputTraceItem::resize() {
    setTextureSize(
        {static_cast<int>(std::ceil(width() * detail_)), static_cast<int>(std::ceil(height() * detail_))});
    update();
}

void InputTraceItem::paint(QPainter* painter) {
    const qreal w = width();
    const qreal h = height();
    // The bands' ground, the line between them and the steering's middle
    painter->setRenderHint(QPainter::Antialiasing);
    painter->fillRect(QRectF(0.0, 0.0, w, h), QColor(255, 255, 255, 10));
    const QColor guide(255, 255, 255, 26);
    painter->fillRect(QRectF(0.0, hud::InputTrace::kPedalHeight, w, 1.0), guide);
    painter->fillRect(QRectF(0.0, hud::InputTrace::kSteeringMiddle, w, 1.0), guide);
    if (!model_)
        return;
    const hud::TraceDrawing drawing = model_->trace().draw(model_->traceNow(), w);
    painter->setBrush(Qt::NoBrush);
    for (const hud::TraceLine& line : drawing.lines) {
        QPainterPath path;
        for (std::size_t i = 0; i < line.points.size(); i++) {
            const QPointF at(line.points[i].x, line.points[i].y);
            if (i == 0)
                path.moveTo(at);
            else
                path.lineTo(at);
        }
        QPen pen(inkOf(line.ink), line.dashed ? 1.1 : 1.5, Qt::SolidLine, Qt::FlatCap, Qt::RoundJoin);
        // In widths of the pen
        if (line.dashed)
            pen.setDashPattern({3.0 / 1.1, 2.0 / 1.1});
        painter->setOpacity(line.opacity);
        painter->setPen(pen);
        painter->drawPath(path);
    }
    painter->setOpacity(1.0);
    for (const hud::TraceClip& clip : drawing.clips)
        painter->fillRect(QRectF(clip.x, 0.0, clip.width, 2.0), HudModel::colour(hud::Tone::Loss));
}

} // namespace lcd
