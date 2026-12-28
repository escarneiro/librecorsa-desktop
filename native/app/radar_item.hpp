#pragma once

#include "hud/cars_about.hpp"

#include <QPointer>
#include <QQuickPaintedItem>
#include <QString>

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
    /// As the Trackside layout has it: a cross on a darker ground, the arcs farther out, each car in its own
    /// colour
    Q_PROPERTY(bool bare MEMBER bare_ NOTIFY bareChanged)
    /// As the Racing line layout has it: only what is beside the car, larger, and a bar on that side
    Q_PROPERTY(bool close MEMBER close_ NOTIFY closeChanged)
    /// As the ACC-Like layout has it: a plate, 11 high for each 8 across, with a zone on each side that
    /// lights up
    Q_PROPERTY(bool zones MEMBER zones_ NOTIFY zonesChanged)
    /// As a layout after another project's HUD has it: "tinypedal", "irdashies", "racevision",
    /// "retro" (no ground: its plate is the layout's) or "blocks"
    Q_PROPERTY(QString guise MEMBER guise_ NOTIFY guiseChanged)
    /// From the middle to the edge (m), in the usual one
    Q_PROPERTY(qreal range MEMBER range_ NOTIFY rangeChanged)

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
    void bareChanged();
    void closeChanged();
    void zonesChanged();
    void guiseChanged();
    void rangeChanged();

protected:
    void geometryChange(const QRectF& now, const QRectF& before) override;

private:
    void resize();
    void paintClose(QPainter* painter, const hud::Radar& radar) const;
    void paintZones(QPainter* painter, const hud::Radar& radar) const;
    void paintTiny(QPainter* painter, const hud::Radar& radar) const;
    /// irDashies' disc, RaceVision's square, Retro's lines or Blocks'
    void paintPanel(QPainter* painter, const hud::Radar& radar) const;

    QPointer<HudModel> model_;
    qreal detail_ = 1.0;
    bool bare_ = false;
    bool close_ = false;
    bool zones_ = false;
    QString guise_;
    qreal range_ = hud::Radar::kRange;
};

} // namespace lcd
