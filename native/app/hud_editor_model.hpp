#pragma once

#include "content/hud_parts.hpp"

#include <QObject>
#include <QPointer>
#include <QQuickItem>
#include <QRectF>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

#include <optional>
#include <utility>
#include <vector>

namespace lcd {

/// Where the HUD's groups are in the layout shown, and the editor that moves them: it works on a copy, kept
/// or dropped at its end
class HudEditorModel : public QObject {
    Q_OBJECT
    /// The layout shown (the HUD says which)
    Q_PROPERTY(QString layout READ layout WRITE setLayout NOTIFY changed)
    /// Its moved groups by name: {x, y (% of the window), scale, hidden}
    Q_PROPERTY(QVariantMap parts READ parts NOTIFY changed)
    Q_PROPERTY(bool editing READ editing NOTIFY editingChanged)
    /// What is on the screen of each group, by name (px, while editing)
    Q_PROPERTY(QVariantMap boxes READ boxes NOTIFY boxesChanged)

public:
    using QObject::QObject;

    QString layout() const { return layout_; }
    void setLayout(const QString& layout);
    QVariantMap parts() const { return shown_; }
    bool editing() const { return draft_.has_value(); }
    QVariantMap boxes() const { return boxes_; }
    /// The player's, as saved
    void setSaved(const HudParts& saved);

    Q_INVOKABLE void begin();
    /// Kept as it stands, or as it was when the editor opened
    Q_INVOKABLE void end(bool keep);

    /// A panel of a group (qml/hud/PartMove.qml), or of another one from now on
    Q_INVOKABLE void add(const QString& part, QQuickItem* panel);
    /// Measures them as they are now, in `on`'s pixels
    Q_INVOKABLE void measure(QQuickItem* on);

    /// A drag: from `part` and `box` as it began, moved by so many pixels of a window of this size
    Q_INVOKABLE void drag(const QString& id, const QVariantMap& part, const QRectF& box, double dx, double dy,
                          double width, double height);
    /// The same by its handle
    Q_INVOKABLE void pull(const QString& id, const QVariantMap& part, const QRectF& box, double dx,
                          double dy);
    Q_INVOKABLE void resize(const QString& id, double by);
    Q_INVOKABLE void hide(const QString& id, bool hidden);
    Q_INVOKABLE void reset(const QString& id);
    Q_INVOKABLE void resetAll();

    /// {x, y}, each 1 or -1: the corner that a group's handle is on
    Q_INVOKABLE QVariantMap handleOf(const QString& id) const;
    /// Where the bar goes, clear of the groups and of the chosen one's handle
    Q_INVOKABLE QPointF barPlace(const QString& chosen, double barWidth, double barHeight, double width,
                                 double height) const;

signals:
    void changed();
    void editingChanged();
    void boxesChanged();
    void kept(const lcd::HudParts& parts);

private:
    HudPart partOf(const QString& id) const;
    void put(const QString& id, const HudPart& part);
    void show();

    QString layout_ = QStringLiteral("blade");
    HudParts saved_;
    std::optional<HudLayoutParts> draft_;
    QVariantMap shown_;
    QVariantMap boxes_;
    std::vector<std::pair<QString, QPointer<QQuickItem>>> panels_;
};

} // namespace lcd
