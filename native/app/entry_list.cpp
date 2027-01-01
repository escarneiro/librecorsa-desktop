#include "app/entry_list.hpp"

#include "net/messages.hpp"

#include <QByteArray>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>

#include <algorithm>

namespace lcd {

namespace {

constexpr auto kFormat = "librecorsa-entries/1";
constexpr std::size_t kMost = 300;
constexpr qsizetype kLongestName = 32;

QString textOf(std::string_view of) {
    return QString::fromUtf8(of.data(), static_cast<qsizetype>(of.size()));
}

/// A name is cut to what is kept first, so that a list read again finds it
QString storedKey(const QString& name) {
    return EntryList::keyOf(name.left(kLongestName));
}

EntryList::Entry checked(const EntryList::Entry& entry) {
    return {.number = entry.number ? net::carNumber(*entry.number) : std::nullopt,
            .team = entry.team ? net::teamName(*entry.team) : std::nullopt};
}

} // namespace

QString EntryList::keyOf(const QString& name) {
    return name.normalized(QString::NormalizationForm_KC).simplified().toLower();
}

EntryList::Entry EntryList::of(std::string_view name) const {
    const auto found = std::ranges::find(entries_, storedKey(textOf(name)), &Kept::key);
    return found != entries_.end() ? found->entry : Entry{};
}

void EntryList::set(std::string_view given, const Entry& entry) {
    const QString name = textOf(given);
    const QString key = storedKey(name);
    if (key.isEmpty())
        return;
    std::erase_if(entries_, [&](const Kept& one) { return one.key == key; });
    if (const Entry good = checked(entry); good != Entry{})
        entries_.push_back({.key = key, .name = name.left(kLongestName), .entry = good});
    if (entries_.size() > kMost)
        entries_.erase(entries_.begin());
}

std::string EntryList::write() const {
    QJsonArray list;
    for (const Kept& one : entries_) {
        QJsonObject row{{"name", one.name}};
        if (one.entry.number)
            row["number"] = textOf(*one.entry.number);
        if (one.entry.team)
            row["team"] = textOf(*one.entry.team);
        list.append(row);
    }
    return QJsonDocument(QJsonObject{{"format", kFormat}, {"entries", list}})
        .toJson(QJsonDocument::Compact)
        .toStdString();
}

EntryList EntryList::read(std::string_view json) {
    EntryList out;
    const QJsonObject all =
        QJsonDocument::fromJson(QByteArray(json.data(), static_cast<qsizetype>(json.size()))).object();
    if (all["format"].toString() != kFormat)
        return out;
    for (const QJsonValue& it : all["entries"].toArray()) {
        const QJsonValue number = it["number"];
        Entry entry;
        if (number.isString() || number.isDouble())
            entry.number = number.toVariant().toString().toStdString();
        if (it["team"].isString())
            entry.team = it["team"].toString().toStdString();
        if (it["name"].isString())
            out.set(it["name"].toString().toStdString(), entry);
    }
    return out;
}

} // namespace lcd
