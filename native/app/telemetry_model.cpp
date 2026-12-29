#include "app/telemetry_model.hpp"

#include <QPointF>

#include <algorithm>
#include <cmath>

namespace lcd {

namespace {

QString text(const std::string& s) {
    return QString::fromStdString(s);
}

} // namespace

void TelemetryModel::open(Laps laps) {
    laps_ = std::move(laps);
    choices_ = lapChoices(laps_.session, laps_.best ? &*laps_.best : nullptr,
                          laps_.latest ? &*laps_.latest : nullptr);
    reference_ = choices_.reference;
    compared_ = choices_.compared;
    compare();
}

void TelemetryModel::close() {
    open({});
}

void TelemetryModel::compare() {
    const LapChoice* reference = choices_.find(reference_);
    const LapChoice* compared = choices_.find(compared_);
    analysis_ = {};
    page_.reset();
    if (reference != nullptr && compared != nullptr)
        analysis_ = compareLaps(*reference->lap, *compared->lap, laps_.turns, laps_.splits);
    if (!analysis_.points.empty())
        page_ = hud::telemetryPage(analysis_, laps_.unit);
    cursor_ = -1;
    emit changed();
    emit cursorChanged();
}

QVariantList TelemetryModel::laps() const {
    QVariantList out;
    for (const LapChoice& lap : choices_.laps)
        out.append(QVariantMap{
            {"id", text(lap.id)},
            {"label", text(hud::lapChoiceName(lap) + " · " + hud::formatLapTime(lap.lap->time))}});
    return out;
}

void TelemetryModel::setReference(const QString& id) {
    if (id == reference() || choices_.find(id.toStdString()) == nullptr)
        return;
    reference_ = id.toStdString();
    compare();
}

void TelemetryModel::setCompared(const QString& id) {
    if (id == compared() || choices_.find(id.toStdString()) == nullptr)
        return;
    compared_ = id.toStdString();
    compare();
}

QVariantMap TelemetryModel::page() const {
    if (!page_)
        return {};
    QVariantList channels;
    for (const hud::TelemetryChannel& channel : page_->channels) {
        QVariantList ticks;
        for (const hud::TelemetryChannel::Tick& tick : channel.ticks)
            ticks.append(QVariantMap{{"y", tick.y}, {"label", text(tick.label)}});
        channels.append(QVariantMap{{"title", text(channel.title)},
                                    {"unit", text(channel.unit)},
                                    {"ticks", ticks},
                                    {"inks", QStringList{text(channel.inks[0]), text(channel.inks[1])}}});
    }
    QVariantList sectors;
    for (const hud::TelemetryPage::Sector& sector : page_->sectors)
        sectors.append(QVariantMap{{"name", text(sector.name)},
                                   {"time", text(sector.time)},
                                   {"delta", text(sector.delta)},
                                   {"ink", text(sector.ink)}});
    QVariantList remarks;
    for (const hud::TelemetryPage::Remark& remark : page_->remarks)
        remarks.append(QVariantMap{{"title", text(remark.title)}, {"detail", text(remark.detail)}});
    QStringList foot;
    for (const std::string& words : page_->foot)
        foot.append(text(words));
    const hud::TelemetryPoint& start = page_->map.lines[1].front();
    return {{"delta", text(page_->delta)},
            {"good", page_->good},
            {"times", QStringList{text(page_->times[0]), text(page_->times[1])}},
            {"channels", channels},
            {"foot", foot},
            {"mapHeight", page_->map.height},
            {"start", QPointF(start.x, start.y)},
            {"sectors", sectors},
            {"remarks", remarks}};
}

void TelemetryModel::setCursor(int place) {
    place = std::clamp(place, -1, lastPlace());
    if (place == cursor_)
        return;
    cursor_ = place;
    emit cursorChanged();
}

int TelemetryModel::placeAt(double x) const {
    using Channel = hud::TelemetryChannel;
    const double share = std::clamp((x - Channel::kLeft) / (Channel::kRight - Channel::kLeft), 0.0, 1.0);
    return static_cast<int>(std::lround(share * lastPlace()));
}

QVariantMap TelemetryModel::at() const {
    if (cursor_ < 0 || !page_)
        return {};
    const auto place = static_cast<std::size_t>(cursor_);
    const hud::TelemetryCursor cursor = hud::telemetryCursor(analysis_, place, laps_.unit);
    QVariantList values;
    for (const std::array<std::string, 2>& both : cursor.values)
        values.append(QVariant(QStringList{text(both[0]), text(both[1])}));
    const hud::TelemetryPoint& on = page_->map.lines[1][place];
    return {{"x", cursor.x},
            {"place", text(cursor.place)},
            {"delta", text(cursor.delta)},
            {"values", values},
            {"map", QPointF(on.x, on.y)}};
}

} // namespace lcd
