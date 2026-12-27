#pragma once

#include "render/glass.hpp"

#include <QQuickItem>

#include <vector>

namespace lcd {

/// Where the interface is frosted glass: the scene behind it is shown blurred (render/glass.hpp). It draws
/// nothing itself; a sheet lays its tint and edges over it. In QML as `GlassArea`.
class GlassArea : public QQuickItem {
    Q_OBJECT
    /// Of the corners, in the interface's units
    Q_PROPERTY(qreal radius READ radius WRITE setRadius NOTIFY radiusChanged)

public:
    explicit GlassArea(QQuickItem* parent = nullptr);
    ~GlassArea() override;

    qreal radius() const { return radius_; }
    void setRadius(qreal radius);

    /// The panes in this window that can be seen, in its pixels
    static std::vector<GlassPane> panesIn(const QQuickWindow& window, qreal pixelRatio);

signals:
    void radiusChanged();

private:
    qreal radius_ = 0.0;
};

} // namespace lcd
