#pragma once

#include <QPointer>
#include <QQuickPaintedItem>
#include <QVariantMap>

namespace lcd {

class TelemetryModel;

/// The lines of one channel of the lap telemetry page, or of its map. In QML as `TelemetryItem`.
class TelemetryItem : public QQuickPaintedItem {
    Q_OBJECT
    /// The TelemetryModel
    Q_PROPERTY(QObject* model READ model WRITE setModel NOTIFY changed)
    /// Which channel, from the top; -1 for the map
    Q_PROPERTY(int channel MEMBER channel_ NOTIFY changed)
    /// The design system's colours by their names, as the page's `ink`s name them
    Q_PROPERTY(QVariantMap inks MEMBER inks_ NOTIFY changed)

public:
    explicit TelemetryItem(QQuickItem* parent = nullptr);

    QObject* model() const;
    void setModel(QObject* model);

    void paint(QPainter* painter) override;

signals:
    void changed();

private:
    QColor ink(const std::string& name, double opacity = 1.0) const;

    QPointer<TelemetryModel> model_;
    int channel_ = 0;
    QVariantMap inks_;
};

} // namespace lcd
