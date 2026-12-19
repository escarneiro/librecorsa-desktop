#include "app/glass_area.hpp"

#include <QQuickWindow>

#include <algorithm>

namespace lcd {

namespace {

std::vector<GlassArea*>& everyArea() {
    static std::vector<GlassArea*> areas;
    return areas;
}

/// Its own opacity times its parents'
qreal seenOpacity(const QQuickItem& item) {
    qreal opacity = 1.0;
    for (const QQuickItem* i = &item; i != nullptr; i = i->parentItem())
        opacity *= i->opacity();
    return opacity;
}

/// Its rectangle in the window, cut to every parent that clips
QRectF seenPart(const QQuickItem& item) {
    QRectF seen = item.mapRectToScene(item.boundingRect());
    for (const QQuickItem* i = item.parentItem(); i != nullptr; i = i->parentItem())
        if (i->clip())
            seen = seen.intersected(i->mapRectToScene(i->boundingRect()));
    return seen;
}

} // namespace

GlassArea::GlassArea(QQuickItem* parent) : QQuickItem(parent) {
    everyArea().push_back(this);
}

GlassArea::~GlassArea() {
    std::erase(everyArea(), this);
}

void GlassArea::setRadius(qreal radius) {
    if (radius == radius_)
        return;
    radius_ = radius;
    emit radiusChanged();
}

std::vector<GlassPane> GlassArea::panesIn(const QQuickWindow& window, qreal pixelRatio) {
    std::vector<GlassArea*> seen;
    for (GlassArea* area : everyArea())
        if (area->window() == &window && area->isVisible() && seenOpacity(*area) > 0.0 &&
            !seenPart(*area).isEmpty())
            seen.push_back(area);
    std::vector<GlassPane> panes;
    for (const GlassArea* area : seen) {
        const QRectF rect = area->mapRectToScene(area->boundingRect());
        const QRectF clip = seenPart(*area);
        const auto px = [pixelRatio](qreal v) { return static_cast<float>(v * pixelRatio); };
        panes.push_back({{px(rect.left()), px(rect.top()), px(rect.right()), px(rect.bottom())},
                         {px(clip.left()), px(clip.top()), px(clip.right()), px(clip.bottom())},
                         px(std::min(area->radius(), std::min(rect.width(), rect.height()) / 2.0)),
                         static_cast<float>(seenOpacity(*area))});
    }
    return panes;
}

} // namespace lcd
