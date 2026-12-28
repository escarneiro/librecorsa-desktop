#pragma once

#include <QPointer>
#include <QQuickPaintedItem>

namespace lcd {

class HudModel;

/// The cars close by, from above, with the player's in the middle, and an arc on the side where one is beside
/// it (the web's `ProximityRadar.tsx`, of `hud/cars_about`). In QML as `RadarItem`.
class RadarItem : public QQuickPaintedItem {
    Q_OBJECT
    /// The HudModel
    Q_PROPERTY(QObject* model READ model WRITE setModel NOTIFY modelChanged)
    /// Pixels drawn for each of the item's own, where the HUD is scaled
    Q_PROPERTY(qreal detail READ detail WRITE setDetail NOTIFY detailChanged)

public:
    explicit RadarItem(QQuickItem* parent = nullptr);

    QObject* model() const;
    void setModel(QObject* model);
    qreal detail() const { return detail_; }
    void setDetail(qreal detail);

    void paint(QPainter* painter) override;

signals:
    void modelChanged();
    void detailChanged();

protected:
    void geometryChange(const QRectF& now, const QRectF& before) override;

private:
    void resize();

    QPointer<HudModel> model_;
    qreal detail_ = 1.0;
};

} // namespace lcd
