#pragma once

#include "sim/circuit_stage.hpp"

#include <QPointer>
#include <QQuickPaintedItem>

#include <optional>
#include <vector>

namespace lcd {

class ShowModel;

/// The circuit of the show before a round: its road draws itself, takes its sectors' colours and rises on
/// walls, over a grid on the floor (the web's `CircuitStage.tsx`). In QML as `CircuitStageItem`.
class CircuitStageItem : public QQuickPaintedItem {
    Q_OBJECT
    /// The ShowModel
    Q_PROPERTY(QObject* model READ model WRITE setModel NOTIFY modelChanged)
    /// Pixels drawn for each of the item's own
    Q_PROPERTY(qreal detail READ detail WRITE setDetail NOTIFY detailChanged)

public:
    explicit CircuitStageItem(QQuickItem* parent = nullptr);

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

    QPointer<ShowModel> model_;
    const Track* track_ = nullptr;
    std::optional<CircuitStage> stage_;
    /// Across the road at each point, level
    std::vector<Vector3> across_;
    double floor_ = 0.0;
    qreal detail_ = 1.0;
};

} // namespace lcd
