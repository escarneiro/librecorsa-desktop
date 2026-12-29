#pragma once

#include <QColor>
#include <QPointer>
#include <QQuickPaintedItem>

namespace lcd {

class ReplayModel;

/// The followed car's pedals and steering over the last seconds of a replay, the newest at the right (the
/// web's `ReplayHud.tsx`). In QML as `ReplayTraceItem`.
class ReplayTraceItem : public QQuickPaintedItem {
    Q_OBJECT
    /// The ReplayModel
    Q_PROPERTY(QObject* model READ model WRITE setModel NOTIFY modelChanged)
    Q_PROPERTY(QColor throttle MEMBER throttle_ NOTIFY inksChanged)
    Q_PROPERTY(QColor brake MEMBER brake_ NOTIFY inksChanged)
    Q_PROPERTY(QColor steering MEMBER steering_ NOTIFY inksChanged)

public:
    explicit ReplayTraceItem(QQuickItem* parent = nullptr);

    QObject* model() const;
    void setModel(QObject* model);

    void paint(QPainter* painter) override;

signals:
    void modelChanged();
    void inksChanged();

private:
    QPointer<ReplayModel> model_;
    QColor throttle_;
    QColor brake_;
    QColor steering_;
};

} // namespace lcd
