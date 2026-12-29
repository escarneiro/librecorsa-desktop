#pragma once

#include <QPointer>
#include <QQuickPaintedItem>

namespace lcd {

class HudModel;

/// The HUD's trace of the pedals and the steering (`hud/input_trace`), drawn anew as the car drives on. In
/// QML as `InputTraceItem`.
class InputTraceItem : public QQuickPaintedItem {
    Q_OBJECT
    /// The HudModel
    Q_PROPERTY(QObject* model READ model WRITE setModel NOTIFY modelChanged)
    /// Pixels drawn for each of the item's own, where the HUD is scaled
    Q_PROPERTY(qreal detail READ detail WRITE setDetail NOTIFY detailChanged)

public:
    explicit InputTraceItem(QQuickItem* parent = nullptr);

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
