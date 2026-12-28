#include "app/hud_editor_model.hpp"

#include <algorithm>

namespace lcd {

namespace {

HudPart partIn(const QVariantMap& map) {
    HudPart out;
    out.x = map.value("x", 0.0).toDouble();
    out.y = map.value("y", 0.0).toDouble();
    out.scale = map.value("scale", 1.0).toDouble();
    out.hidden = map.value("hidden", false).toBool();
    return out;
}

HudBox boxOf(const QRectF& r) {
    return {r.x(), r.y(), r.width(), r.height()};
}

/// What of a panel is seen: itself, or, of one that only holds others, those shown (a column can be wider
/// than what is in it). Nothing for one too small to take hold of (the web's `panelBox`)
QRectF seenOf(const QQuickItem& panel, const QQuickItem* on) {
    QRectF out;
    const auto take = [&](const QQuickItem& item) {
        const QRectF box = item.mapRectToItem(on, QRectF(0.0, 0.0, item.width(), item.height()));
        if (box.width() >= 4.0 && box.height() >= 4.0)
            out |= box;
    };
    if (!panel.flags().testFlag(QQuickItem::ItemHasContents))
        for (const QQuickItem* child : panel.childItems())
            if (child->isVisible() && child->opacity() > 0.0)
                take(*child);
    if (out.isNull())
        take(panel);
    out = QRectF(QPointF(qRound(out.left()), qRound(out.top())),
                 QPointF(qRound(out.right()), qRound(out.bottom())));
    return out.width() < 20.0 || out.height() < 16.0 ? QRectF() : out;
}

} // namespace

void HudEditorModel::setLayout(const QString& layout) {
    if (layout == layout_)
        return;
    layout_ = layout;
    show();
}

void HudEditorModel::setSaved(const HudParts& saved) {
    if (saved == saved_)
        return;
    saved_ = saved;
    show();
}

void HudEditorModel::show() {
    HudLayoutParts now;
    if (draft_)
        now = *draft_;
    else if (const auto found = saved_.find(layout_.toStdString()); found != saved_.end())
        now = found->second;
    QVariantMap out;
    for (const auto& [id, part] : now)
        out[QString::fromStdString(id)] =
            QVariantMap{{"x", part.x}, {"y", part.y}, {"scale", part.scale}, {"hidden", part.hidden}};
    if (out == shown_)
        return;
    shown_ = out;
    emit changed();
}

void HudEditorModel::begin() {
    if (draft_)
        return;
    const auto found = saved_.find(layout_.toStdString());
    draft_ = found != saved_.end() ? found->second : HudLayoutParts{};
    emit editingChanged();
}

void HudEditorModel::end(bool keep) {
    if (!draft_)
        return;
    const HudLayoutParts draft = *std::exchange(draft_, std::nullopt);
    if (keep) {
        HudParts next = saved_;
        if (draft.empty())
            next.erase(layout_.toStdString());
        else
            next[layout_.toStdString()] = draft;
        if (next != saved_)
            emit kept(next);
    }
    show();
    emit editingChanged();
}

void HudEditorModel::add(const QString& part, QQuickItem* panel) {
    std::erase_if(panels_, [panel](const auto& one) { return one.second.isNull() || one.second == panel; });
    panels_.emplace_back(part, panel);
}

void HudEditorModel::measure(QQuickItem* on) {
    QVariantMap out;
    for (const auto& [part, panel] : panels_) {
        if (!panel || !panel->isVisible())
            continue;
        const QRectF seen = seenOf(*panel, on);
        if (!seen.isNull())
            out[part] = out.contains(part) ? out[part].toRectF().united(seen) : seen;
    }
    if (out == boxes_)
        return;
    boxes_ = out;
    emit boxesChanged();
}

HudPart HudEditorModel::partOf(const QString& id) const {
    return partIn(shown_.value(id).toMap());
}

void HudEditorModel::put(const QString& id, const HudPart& part) {
    if (!draft_ || !isHudPart(id.toStdString()))
        return;
    if (const auto kept = keptHudPart(part))
        (*draft_)[id.toStdString()] = *kept;
    else
        draft_->erase(id.toStdString());
    show();
}

void HudEditorModel::drag(const QString& id, const QVariantMap& part, const QRectF& box, double dx, double dy,
                          double width, double height) {
    if (width > 0.0 && height > 0.0)
        put(id, draggedHudPart(partIn(part), boxOf(box), dx, dy, width, height));
}

void HudEditorModel::pull(const QString& id, const QVariantMap& part, const QRectF& box, double dx,
                          double dy) {
    put(id, pulledHudPart(partIn(part), boxOf(box), hudHandle(id.toStdString()), dx, dy));
}

void HudEditorModel::resize(const QString& id, double by) {
    HudPart part = partOf(id);
    part.scale *= 1.0 + by;
    put(id, part);
}

void HudEditorModel::hide(const QString& id, bool hidden) {
    HudPart part = partOf(id);
    part.hidden = hidden;
    put(id, part);
}

void HudEditorModel::reset(const QString& id) {
    put(id, HudPart{});
}

void HudEditorModel::resetAll() {
    if (!draft_)
        return;
    draft_->clear();
    show();
}

QVariantMap HudEditorModel::handleOf(const QString& id) const {
    const HudHandle handle = hudHandle(id.toStdString());
    return {{"x", handle.x}, {"y", handle.y}};
}

QPointF HudEditorModel::barPlace(const QString& chosen, double barWidth, double barHeight, double width,
                                 double height) const {
    std::vector<HudReach> reach;
    for (const char* id : kHudParts)
        if (const auto box = boxes_.constFind(QLatin1String(id)); box != boxes_.constEnd())
            reach.push_back({boxOf(box->toRectF().adjusted(-4.0, -4.0, 4.0, 4.0)), 1.0});
    if (const auto box = boxes_.constFind(chosen); box != boxes_.constEnd())
        reach.push_back({hudHandleBox(boxOf(box->toRectF()), hudHandle(chosen.toStdString())), 4.0});
    const HudPlace at = hudBarPlace(reach, barWidth, barHeight, width, height);
    return {at.x, at.y};
}

} // namespace lcd
