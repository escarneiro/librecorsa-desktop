#pragma once

#include <QPointer>
#include <QQuickPaintedItem>

namespace lcd {

class HudModel;

/// The pedals of the last seconds as TinyPedal's trailing graph draws them (5 s, with the wheel's force, and
/// where wheels lock or spin), or as RaceVision's filled one (3 s) (the web's `TinyPedalHud.tsx` and
/// `RaceVisionHud.tsx`, of `hud::PedalTrail`). In QML as `PedalTrailItem`.
class PedalTrailItem : public QQuickPaintedItem {
    Q_OBJECT
    /// The HudModel
    Q_PROPERTY(QObject* model READ model WRITE setModel NOTIFY modelChanged)
    /// Pixels drawn for each of the item's own, where the HUD is scaled
    Q_PROPERTY(qreal detail READ detail WRITE setDetail NOTIFY detailChanged)
    /// RaceVision's
    Q_PROPERTY(bool filled MEMBER filled_ NOTIFY filledChanged)

public:
    explicit PedalTrailItem(QQuickItem* parent = nullptr);

    QObject* model() const;
    void setModel(QObject* model);
    qreal detail() const { return detail_; }
    void setDetail(qreal detail);

    void paint(QPainter* painter) override;

signals:
    void modelChanged();
    void detailChanged();
    void filledChanged();

protected:
    void geometryChange(const QRectF& now, const QRectF& before) override;

private:
    void resize();
    void paintLines(QPainter* painter) const;
    void paintFilled(QPainter* painter) const;

    QPointer<HudModel> model_;
    qreal detail_ = 1.0;
    bool filled_ = false;
};

} // namespace lcd
