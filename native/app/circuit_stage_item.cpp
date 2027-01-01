#include "app/circuit_stage_item.hpp"

#include "app/show_model.hpp"

#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <numeric>

namespace lcd {

namespace {

const QColor kVoid(0x08, 0x09, 0x0d);
const QColor kCarbon(0x11, 0x13, 0x1a);
const QColor kLine(0x26, 0x2b, 0x3d);
const QColor kSlate(0x8e, 0x96, 0xaa);
const QColor kFog(0xc5, 0xcb, 0xd8);
const QColor kChalk(0xf5, 0xf7, 0xfa);
const QColor kVolt(0xcc, 0xff, 0x00);
const std::array<QColor, 3> kSectors{QColor(0x00, 0xe5, 0xff), kVolt, QColor(0xff, 0x6b, 0x8a)};

double easeOut(double t) {
    const double x = std::clamp(t, 0.0, 1.0);
    return 1.0 - std::pow(1.0 - x, 3.0);
}

double easeInOut(double t) {
    const double x = std::clamp(t, 0.0, 1.0);
    return x * x * (3.0 - 2.0 * x);
}

QPointF onto(const StagePoint& p) {
    return {p.x, p.y};
}

QPen line(const QColor& colour, double width) {
    return {colour, width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin};
}

void glow(QPainter& painter, QPointF at, double radius, double middle, const QColor& colour,
          double strength) {
    QRadialGradient light(at, radius);
    light.setColorAt(0.0, kChalk);
    light.setColorAt(middle, colour);
    light.setColorAt(1.0, Qt::transparent);
    painter.setOpacity(strength);
    painter.setPen(Qt::NoPen);
    painter.setBrush(light);
    painter.drawEllipse(at, radius, radius);
    painter.setBrush(Qt::NoBrush);
}

struct Pin {
    QPointF at;
    QPointF foot;
    double radius = 0.0;
    double appears = 0.0;
    int number = 0;
    QColor colour;
};
struct Tag {
    QPointF at;
    double radius = 0.0;
};

/// Apart from each other and from the sectors' tags
void spread(std::vector<Pin>& pins, const std::vector<Tag>& tags, double radius) {
    const double apart = radius * 2.35;
    const auto distance = [](QPointF d) {
        const double length = std::hypot(d.x(), d.y());
        return length > 0.0 ? length : 0.1;
    };
    for (int pass = 0; pass < 4; ++pass)
        for (std::size_t i = 0; i < pins.size(); ++i) {
            for (const Tag& tag : tags) {
                const QPointF d = pins[i].at - tag.at;
                const double away = distance(d);
                const double need = radius + tag.radius + 3.0;
                if (away < need)
                    pins[i].at += d / away * (need - away);
            }
            for (std::size_t j = i + 1; j < pins.size(); ++j) {
                const QPointF d = pins[j].at - pins[i].at;
                const double away = distance(d);
                if (away < apart) {
                    const QPointF push = d / away * ((apart - away) * 0.52);
                    pins[i].at -= push;
                    pins[j].at += push;
                }
            }
        }
}

} // namespace

CircuitStageItem::CircuitStageItem(QQuickItem* parent) : QQuickPaintedItem(parent) {
    setAntialiasing(true);
}

QObject* CircuitStageItem::model() const {
    return model_;
}

void CircuitStageItem::setModel(QObject* model) {
    auto* show = qobject_cast<ShowModel*>(model);
    if (show == model_)
        return;
    if (model_)
        disconnect(model_, nullptr, this, nullptr);
    model_ = show;
    if (model_)
        connect(model_, &ShowModel::timeChanged, this, [this] {
            if (isVisible())
                update();
        });
    emit modelChanged();
    update();
}

void CircuitStageItem::setDetail(qreal detail) {
    if (detail == detail_ || !(detail > 0.0))
        return;
    detail_ = detail;
    resize();
    emit detailChanged();
}

void CircuitStageItem::geometryChange(const QRectF& now, const QRectF& before) {
    QQuickPaintedItem::geometryChange(now, before);
    resize();
}

void CircuitStageItem::resize() {
    setTextureSize(
        {static_cast<int>(std::ceil(width() * detail_)), static_cast<int>(std::ceil(height() * detail_))});
    update();
}

void CircuitStageItem::paint(QPainter* to) {
    const double w = width();
    const double h = height();
    if (!model_ || model_->track() == nullptr || w < 2.0 || h < 2.0)
        return;
    if (track_ != model_->track()) {
        track_ = model_->track();
        stage_ = circuitStage(*track_);
        across_.clear();
        if (stage_) {
            const std::vector<CircuitStage::Point>& points = stage_->points;
            double lowest = std::numeric_limits<double>::infinity();
            for (std::size_t i = 0; i < points.size(); ++i) {
                const Vector3& before = points[(i + points.size() - 1) % points.size()].at;
                const Vector3& after = points[(i + 1) % points.size()].at;
                const double x = after.x - before.x;
                const double z = after.z - before.z;
                const double length = std::hypot(x, z);
                const double over = length > 0.0 ? length : 1.0;
                across_.push_back({-z / over, 0.0, x / over});
                lowest = std::min(lowest, points[i].at.y);
            }
            floor_ = lowest - stage_->radius * 0.02;
        }
    }
    if (!stage_)
        return;
    QPainter& painter = *to;
    painter.scale(static_cast<double>(textureSize().width()) / w,
                  static_cast<double>(textureSize().height()) / h);
    painter.setRenderHint(QPainter::Antialiasing);

    const CircuitStage& stage = *stage_;
    const std::vector<CircuitStage::Point>& points = stage.points;
    const std::size_t n = points.size();
    const double t = model_->time();
    const double least = std::min(w, h);
    const bool upright = h > w;
    const bool low = h < 512.0;
    const StageView view{.yaw = stage.yaw(t),
                         .pitch = (upright ? 54.0 : 46.0) * std::numbers::pi / 180.0,
                         .width = w,
                         .height = h,
                         .middleX = w * (upright     ? 0.5
                                         : h < 500.0 ? 0.62
                                                     : 0.55),
                         .middleY = h * (upright ? 0.39
                                         : low   ? 0.42
                                                 : 0.44),
                         .fill = upright ? 0.9
                                 : low   ? 0.78
                                         : 0.84};
    const auto seen = [&](const Vector3& at) { return projected(stage, view, at); };

    const double drawn = easeOut((t - 0.15) / 3.35);
    const double coloured = easeOut((t - 4.1) / 2.1);
    const double risen = easeInOut((t - 5.4) / 2.8);
    const Vector3 up{0.0, risen * stage.radius * CircuitStage::kWall, 0.0};
    const bool walls = up.y > 0.01;
    const double half = stage.radius * CircuitStage::kHalfRoad;
    const double lineWidth = std::max(2.0, least / 260.0);

    // On the ground, and on the walls
    struct Edge {
        StagePoint ground;
        StagePoint top;
    };
    std::vector<Edge> middle(n);
    std::vector<Edge> left(n);
    std::vector<Edge> right(n);
    QPointF centre;
    for (std::size_t i = 0; i < n; ++i) {
        const Vector3& at = points[i].at;
        const Vector3 side = across_[i] * half;
        middle[i] = {seen(at), seen(at + up)};
        left[i] = {seen(at + side), seen(at + side + up)};
        right[i] = {seen(at - side), seen(at - side + up)};
        centre += onto(middle[i].top) / static_cast<double>(n);
    }

    // The floor's grid, and a ring
    if (const double strength = easeOut(t / 1.2) * 0.28; strength > 0.01) {
        painter.setPen(QPen(kLine, 1.0));
        const double reach = stage.radius * 1.25;
        for (int k = -6; k <= 6; ++k) {
            const double f = k / 6.0;
            painter.setOpacity(strength * (1.0 - std::abs(f) * 0.65) * (k == 0 ? 1.15 : 0.72));
            painter.drawLine(onto(seen({-reach, floor_, f * reach})), onto(seen({reach, floor_, f * reach})));
            painter.drawLine(onto(seen({f * reach, floor_, -reach})), onto(seen({f * reach, floor_, reach})));
        }
        painter.setOpacity(strength * 0.85);
        QPolygonF ring;
        for (int i = 0; i <= 72; ++i) {
            const double a = i / 72.0 * 2.0 * std::numbers::pi;
            ring << onto(
                seen({std::cos(a) * stage.radius * 1.12, floor_, std::sin(a) * stage.radius * 1.12}));
        }
        painter.drawPolyline(ring);
    }

    const std::vector<CircuitStage::Sector> sectors = stage.sectors();
    const auto splits = [&](std::size_t i) {
        return std::ranges::any_of(sectors, [&](const CircuitStage::Sector& it) { return it.start == i; });
    };
    // As much of the road as is drawn yet, by its pieces' first points
    std::size_t pieces = 0;
    while (pieces < (stage.closed ? n : n - 1) && points[pieces].u <= drawn)
        ++pieces;
    const auto after = [&](std::size_t i) { return (i + 1) % n; };
    const auto colourOf = [&](std::size_t i) {
        return points[i].u <= coloured ? kSectors[static_cast<std::size_t>(points[i].sector - 1)] : kFog;
    };

    // Its light on the floor, its shadow, and its foot
    painter.setOpacity(0.08 + 0.08 * risen);
    for (std::size_t i = 0; i < pieces; ++i) {
        painter.setPen(line(colourOf(i), lineWidth * 6.5));
        painter.drawLine(onto(middle[i].ground), onto(middle[after(i)].ground));
    }
    const QPointF under(0.0, lineWidth * (1.2 + 1.6 * risen));
    QPainterPath shadow;
    for (std::size_t i = 0; i < pieces; ++i) {
        if (i == 0)
            shadow.moveTo(onto(middle[i].ground) + under);
        shadow.lineTo(onto(middle[after(i)].ground) + under);
    }
    painter.setOpacity(0.85);
    painter.strokePath(shadow, line(kVoid, lineWidth * 4.2));
    if (walls) {
        painter.setOpacity(0.45);
        for (std::size_t i = 0; i < pieces; ++i) {
            painter.setPen(line(colourOf(i), lineWidth * 0.9));
            painter.drawLine(onto(left[i].ground), onto(left[after(i)].ground));
            painter.drawLine(onto(right[i].ground), onto(right[after(i)].ground));
        }
    }

    // The walls and the road on them, the farthest first
    std::vector<std::size_t> order(pieces);
    std::iota(order.begin(), order.end(), std::size_t{0});
    std::ranges::stable_sort(order, std::greater{}, [&](std::size_t i) {
        return middle[i].ground.depth + middle[after(i)].ground.depth;
    });
    const auto fill = [&](const QPolygonF& shape, const QColor& colour, double opacity) {
        painter.setOpacity(std::clamp(opacity, 0.0, 1.0));
        painter.setPen(Qt::NoPen);
        painter.setBrush(colour);
        painter.drawPolygon(shape);
        painter.setBrush(Qt::NoBrush);
    };
    for (const std::size_t i : order) {
        const std::size_t k = after(i);
        const QColor colour = colourOf(i);
        if (walls) {
            const bool leftNearer =
                left[i].ground.depth + left[k].ground.depth < right[i].ground.depth + right[k].ground.depth;
            const std::vector<Edge>& near = leftNearer ? left : right;
            const std::vector<Edge>& far = leftNearer ? right : left;
            const auto wall = [&](const std::vector<Edge>& of) {
                return QPolygonF{onto(of[i].ground), onto(of[k].ground), onto(of[k].top), onto(of[i].top)};
            };
            fill(wall(far), colour, 0.14 * risen);
            fill(wall(near), kVoid, 0.68 * risen);
            fill(wall(near), colour,
                 (0.18 + 0.4 * wallLight(points[i].at, points[k].at, view.yaw)) *
                     std::min(1.0, risen * 1.15));
            const bool split = splits(i);
            if (split || i % 14 == 0) {
                painter.setOpacity((split ? 0.78 : 0.3) * risen);
                painter.setPen(line(split ? kChalk : colour, split ? 1.6 : 0.9));
                painter.drawLine(onto(near[i].ground), onto(near[i].top));
            }
        }
        fill({onto(left[i].top), onto(left[k].top), onto(right[k].top), onto(right[i].top)}, kCarbon, 0.92);
        painter.setOpacity(0.95);
        painter.setPen(line(colour, std::max(1.4, lineWidth * 0.78)));
        painter.drawLine(onto(left[i].top), onto(left[k].top));
        painter.drawLine(onto(right[i].top), onto(right[k].top));
        if (i > 0 && splits(i) && points[i].u <= coloured) {
            painter.setOpacity(0.85);
            painter.setPen(line(kChalk, 1.6));
            painter.drawLine(onto(left[i].top), onto(right[i].top));
        }
    }

    // Along its middle
    painter.setOpacity(0.25);
    for (std::size_t i = 0; i < pieces; ++i) {
        painter.setPen(line(colourOf(i), lineWidth * 2.4));
        painter.drawLine(onto(middle[i].top), onto(middle[after(i)].top));
    }
    QPainterPath along;
    for (std::size_t i = 0; i < pieces; ++i) {
        if (i == 0)
            along.moveTo(onto(middle[i].top));
        along.lineTo(onto(middle[after(i)].top));
    }
    painter.setOpacity(0.55);
    painter.strokePath(along, line(kChalk, std::max(0.9, lineWidth * 0.4)));

    // Where it is being drawn, and then coloured
    const auto spark = [&](double share, const QColor& colour, double strength) {
        const auto at = static_cast<std::size_t>(share * static_cast<double>(n - 1));
        glow(painter, onto(middle[std::min(n - 1, at)].top), lineWidth * 7.5, 0.32, colour, strength);
    };
    if (drawn > 0.01 && drawn < 0.995) {
        spark(drawn, kVolt, 0.95);
    } else if (coloured > 0.01 && coloured < 0.995) {
        const auto at = std::min(n - 1, static_cast<std::size_t>(coloured * static_cast<double>(n - 1)));
        spark(coloured, kSectors[static_cast<std::size_t>(points[at].sector - 1)], 0.85);
    }

    // The start's line, chequered
    if (t > 3.1) {
        painter.setOpacity(easeOut((t - 3.1) / 0.5));
        const QPointF at = onto(middle[0].top);
        const QPointF step = onto(middle[after(0)].top) - at;
        const double length = std::hypot(step.x(), step.y());
        const QPointF ahead = length > 0.0 ? step / length : QPointF(1.0, 0.0);
        const QPointF across(-ahead.y(), ahead.x());
        const QPointF deck = onto(left[0].top) - onto(right[0].top);
        const double cell =
            std::max(3.2, std::max(std::hypot(deck.x(), deck.y()) * 1.15, lineWidth * 8.0) / 6.0);
        if (walls) {
            painter.setPen(line(kChalk, 1.8));
            painter.drawLine(onto(left[0].ground), onto(left[0].top));
            painter.drawLine(onto(right[0].ground), onto(right[0].top));
        }
        const auto box = [&](double u0, double u1, double v0, double v1) {
            return QPolygonF{at + across * u0 + ahead * v0, at + across * u1 + ahead * v0,
                             at + across * u1 + ahead * v1, at + across * u0 + ahead * v1};
        };
        painter.setPen(Qt::NoPen);
        painter.setBrush(kVoid);
        painter.drawPolygon(box(-3.0 * cell - 1.4, 3.0 * cell + 1.4, -cell - 1.4, cell + 1.4));
        painter.setBrush(kChalk);
        for (int row = 0; row < 2; ++row)
            for (int column = row; column < 6; column += 2)
                painter.drawPolygon(
                    box((column - 3) * cell, (column - 2) * cell, (row - 1) * cell, row * cell));
        painter.setBrush(Qt::NoBrush);
    }

    // The sectors' tags, outward from the middle
    const double tagSize = std::max(11.0, least / 60.0);
    std::vector<Tag> tags;
    QFont font(QStringLiteral("Geist Mono"));
    font.setPixelSize(static_cast<int>(std::lround(tagSize)));
    font.setWeight(QFont::ExtraBold);
    painter.setFont(font);
    for (std::size_t i = 0; i < sectors.size(); ++i) {
        const double appears = easeOut((t - 7.1 - static_cast<double>(i) * 0.25) / 0.42);
        if (appears <= 0.0)
            continue;
        const QPointF foot = onto(middle[sectors[i].middle].top);
        const QPointF step = foot - centre;
        const double length = std::hypot(step.x(), step.y());
        const QPointF out = step / (length > 0.0 ? length : 1.0);
        const QPointF at = foot + out * (tagSize * (upright ? 2.8 : 3.5));
        const double wide = tagSize * 2.75;
        const double tall = tagSize * 1.6;
        tags.push_back({at, std::max(wide, tall) * 0.62});
        const QColor colour = kSectors[static_cast<std::size_t>(sectors[i].sector - 1)];
        painter.setOpacity(appears * 0.65);
        painter.setPen(line(colour, 1.2));
        painter.drawLine(foot, at - QPointF(out.x() * wide * 0.35, out.y() * tall * 0.35));
        painter.setOpacity(appears);
        const QRectF box(at.x() - wide / 2.0, at.y() - tall / 2.0, wide, tall);
        painter.setPen(line(colour, 1.6));
        painter.setBrush(kVoid);
        painter.drawPolygon(QPolygonF{box.topLeft(), box.topRight() - QPointF(4.0, 0.0),
                                      box.topRight() + QPointF(0.0, 4.0), box.bottomRight(),
                                      box.bottomLeft()});
        painter.setBrush(Qt::NoBrush);
        painter.fillRect(QRectF(box.topLeft(), QSizeF(3.5, tall)), colour);
        painter.drawText(box.translated(1.5, 0.5), Qt::AlignCenter,
                         QStringLiteral("S%1").arg(sectors[i].sector));
    }

    // The corners' numbers, on pins
    const double size = std::max(11.0, least / 58.0);
    std::vector<Pin> pins;
    for (std::size_t i = 0; i < stage.turns.size(); ++i) {
        const double appears = easeOut((t - 7.6 - static_cast<double>(i) * 0.12) / 0.38);
        if (appears <= 0.0)
            continue;
        const CircuitStage::Turn& turn = stage.turns[i];
        const QPointF foot = onto(middle[turn.at].top);
        pins.push_back({foot - QPointF(0.0, size * 1.85), foot, size * 0.94 * appears, appears, turn.number,
                        colourOf(turn.at)});
    }
    spread(pins, tags, size * 0.94);
    font = QFont(QStringLiteral("Chakra Petch"));
    font.setItalic(true);
    font.setPixelSize(static_cast<int>(std::lround(size)));
    font.setWeight(QFont::Bold);
    painter.setFont(font);
    for (const Pin& pin : pins) {
        painter.setOpacity(pin.appears);
        painter.setPen(line(kSlate, 1.0));
        painter.drawLine(pin.foot, pin.at);
        painter.setPen(line(pin.colour, 1.6));
        painter.setBrush(kVoid);
        painter.drawEllipse(pin.at, pin.radius, pin.radius);
        painter.setBrush(Qt::NoBrush);
        painter.setPen(kChalk);
        painter.drawText(QRectF(pin.at.x() - 20.0, pin.at.y() - 19.5, 40.0, 40.0), Qt::AlignCenter,
                         QString::number(pin.number));
    }

    // A light that laps it
    if (t > 9.8) {
        constexpr std::size_t kTrail = 22;
        const double appears = easeOut((t - 9.8) / 0.55);
        const double lap = (t - 9.8) / 6.4;
        const std::size_t head =
            std::min(n - 1, static_cast<std::size_t>((lap - std::floor(lap)) * static_cast<double>(n)));
        for (std::size_t s = std::min(kTrail, n - 1); s >= 1; --s) {
            const std::size_t from = (head + n - s) % n;
            const std::size_t next = after(from);
            if (!stage.closed && next < from)
                continue;
            const double share = 1.0 - static_cast<double>(s) / static_cast<double>(kTrail);
            painter.setOpacity(appears * share * share * 0.92);
            painter.setPen(line(share > 0.68 ? kChalk : kVolt, lineWidth * (0.7 + 1.8 * share)));
            painter.drawLine(onto(middle[from].top), onto(middle[next].top));
        }
        glow(painter, onto(middle[head].top), lineWidth * 8.5, 0.3, kVolt, appears);
    }
    painter.setOpacity(1.0);
}

} // namespace lcd
