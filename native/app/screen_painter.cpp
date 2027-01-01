#include "app/screen_painter.hpp"

#include <QFont>
#include <QFontMetricsF>
#include <QImage>
#include <QPainter>
#include <QString>

#include <algorithm>
#include <cstring>

namespace lcd {

namespace {

QColor colourOf(const ScreenColour& c) {
    return {c[0], c[1], c[2]};
}

void write(QPainter& painter, const Stroke& stroke) {
    QFont font;
    // The web's "Arial, Helvetica, sans-serif"
    font.setFamilies({QStringLiteral("Arial"), QStringLiteral("Helvetica"), QStringLiteral("Liberation Sans"), QStringLiteral("Sans Serif")});
    font.setPixelSize(std::max(1, stroke.size));
    font.setWeight(stroke.light ? QFont::Normal : QFont::Bold);
    // Of a picture that is seen from anywhere, not of the screen's pixels
    font.setHintingPreference(QFont::PreferNoHinting);
    const QString words = QString::fromStdString(stroke.words);
    const QFontMetricsF metrics(font);
    const double width = metrics.horizontalAdvance(words);
    double narrow = stroke.narrow;
    if (stroke.widest > 0.0 && width * narrow > stroke.widest)
        narrow = stroke.widest / width;
    painter.save();
    painter.translate(stroke.box[0], stroke.box[1]);
    painter.scale(narrow, 1.0);
    const double left = stroke.align == Stroke::Align::Left ? 0.0 : stroke.align == Stroke::Align::Centre ? -width / 2.0 : -width;
    const double down = stroke.byMiddle ? (metrics.ascent() - metrics.descent()) / 2.0 : 0.0;
    if (stroke.plate > 0.0) {
        const double wide =
            std::min(stroke.widest > 0.0 ? stroke.widest : width + stroke.plate, width + stroke.plate);
        painter.fillRect(QRectF(-wide / 2.0, -stroke.size / 2.0 - 1.0, wide, stroke.size + 2.0), Qt::black);
    }
    painter.setFont(font);
    painter.setPen(colourOf(stroke.colour));
    painter.drawText(QPointF(left, down), words);
    painter.restore();
}

} // namespace

Image paintScreen(const CarDash::Change& change) {
    QImage canvas(change.width, change.height, QImage::Format_RGBA8888_Premultiplied);
    canvas.fill(Qt::transparent);
    QPainter painter(&canvas);
    painter.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
    painter.scale(static_cast<double>(change.width) / change.units[0],
                  static_cast<double>(change.height) / change.units[1]);
    for (const Stroke& stroke : change.page) {
        if (stroke.words.empty())
            painter.fillRect(QRectF(stroke.box[0], stroke.box[1], stroke.box[2], stroke.box[3]), colourOf(stroke.colour));
        else
            write(painter, stroke);
    }
    painter.end();
    const QImage page = std::move(canvas).convertToFormat(QImage::Format_RGBA8888);

    Image out{change.width, change.height, {}};
    const std::size_t line = static_cast<std::size_t>(change.width) * 4;
    if (change.over != nullptr)
        out.pixels = change.over->pixels;
    else
        out.pixels.resize(line * static_cast<std::size_t>(change.height));
    for (int y = 0; y < change.height; y++) {
        const uchar* from = page.constScanLine(y);
        std::uint8_t* to = out.pixels.data() + line * static_cast<std::size_t>(y);
        if (change.over == nullptr) {
            std::memcpy(to, from, line);
            for (std::size_t x = 0; x < line; x += 4)
                if (to[x + 3] == 0)
                    to[x] = to[x + 1] = to[x + 2] = 255;
            continue;
        }
        // The dial's own opacity stays, which may mean how it shines
        for (std::size_t x = 0; x < line; x += 4) {
            const int share = from[x + 3];
            for (std::size_t c = 0; c < 3; c++)
                to[x + c] = static_cast<std::uint8_t>((from[x + c] * share + to[x + c] * (255 - share) + 127) / 255);
        }
    }
    return out;
}

} // namespace lcd
