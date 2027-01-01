#include "app/career_model.hpp"

#include "career/career_view.hpp"

#include <QDateTime>
#include <QRandomGenerator>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <exception>
#include <fstream>
#include <utility>

namespace lcd {

using namespace career;

namespace {

double now() {
    return static_cast<double>(QDateTime::currentMSecsSinceEpoch());
}

template <typename Names> std::optional<std::size_t> placeIn(const Names& names, const QString& name) {
    for (std::size_t i = 0; i < names.size(); i++)
        if (name == QLatin1String(names.at(i).data(), static_cast<qsizetype>(names.at(i).size())))
            return i;
    return {};
}

} // namespace

void CareerModel::useFolder(const std::optional<std::filesystem::path>& folder) {
    file_.reset();
    loose_ = {};
    summaries_.clear();
    bases_.clear();
    left_.reset();
    if (folder)
        file_.emplace(*folder);
    // Started and never finished, as the program ended meanwhile: settled now
    for (const Career& c : save().careers) {
        if (left_ || c.status != Career::Status::Active || !c.season || !c.season->racing)
            continue;
        if (const std::optional<RacePlan> plan = racePlan(c, lapLengthOf, code_);
            plan && plan->round == *c.season->racing)
            left_ = Unfinished{c.id, *plan};
    }
    open_ = left_ ? left_->career : std::string();
    refresh();
    if (left_)
        emit screenAsked();
}

void CareerModel::setPages(const Installed& here, const GameContent* content, const std::string& playerCode,
                           const Catalogue* offered) {
    code_ = playerCode;
    pages_ = CareerPages(here, content, playerCode, offered);
    refresh();
}

void CareerModel::setDownloads(ContentDownloads* downloads, std::function<void()> ask) {
    downloads_ = downloads;
    askServer_ = std::move(ask);
    connect(downloads_, &ContentDownloads::progressed, this, &CareerModel::downloadsChanged);
}

QVariantMap CareerModel::downloading(const QStringList& packages) const {
    QVariantMap out{{"state", ""}, {"progress", 0.0}, {"error", ""}};
    if (!downloads_)
        return out;
    using State = ContentDownloads::Progress::State;
    std::uint64_t got = 0;
    std::uint64_t total = 0;
    int rank = -1;
    // The one furthest from done tells: failed, then downloading, checking, waiting
    static const std::map<State, std::pair<int, const char*>> kRank{{State::Queued, {1, "queued"}},
                                                                    {State::Checking, {2, "checking"}},
                                                                    {State::Downloading, {3, "downloading"}},
                                                                    {State::Failed, {4, "failed"}}};
    for (const QString& id : packages) {
        const std::optional<ContentDownloads::Progress> p = downloads_->progress(id);
        if (!p)
            continue;
        got += p->got;
        total += p->total;
        const auto& [r, name] = kRank.at(p->state);
        if (r > rank) {
            rank = r;
            out["state"] = QString(name);
            out["error"] = p->error;
        }
    }
    out["progress"] = total > 0 ? static_cast<double>(got) / static_cast<double>(total) : 0.0;
    return out;
}

void CareerModel::download(const QStringList& packages) {
    if (!downloads_)
        return;
    for (const QString& id : packages)
        if (const QString why = downloads_->download(id); !why.isEmpty()) {
            trouble_ = why;
            emit loadingChanged();
            return;
        }
}

void CareerModel::cancelDownload(const QStringList& packages) {
    if (downloads_)
        for (const QString& id : packages)
            downloads_->cancel(id);
}

void CareerModel::commit() {
    if (file_) {
        try {
            file_->write();
        } catch (const std::exception& e) {
            emit failed(QString::fromUtf8(e.what()));
        }
    }
    refresh();
}

template <typename Change> void CareerModel::change(Change&& change) {
    Career* career = open();
    if (career != nullptr && change(*career))
        commit();
    else
        // A control that showed the new value goes back
        refresh();
}

const RetryBase* CareerModel::baseOf(const std::string& id) const {
    const auto found = bases_.find(id);
    return found != bases_.end() ? &found->second : nullptr;
}

void CareerModel::refresh() {
    const CareerSave& all = save();
    const auto careerOf = [&](const std::string& id) { return save().find(id); };
    hub_ = pages_.hub(all);
    const Career* shown = open();
    if (shown == nullptr)
        open_.clear();
    career_ = shown != nullptr ? pages_.career(*shown) : QVariantMap();

    summary_.clear();
    if (!summaries_.empty() && shown != nullptr) {
        if (const auto* round = std::get_if<RoundSummary>(&summaries_.front());
            round && round->career == open_) {
            if (const std::optional<Season> season = seasonRaced(*shown, round->series)) {
                summary_ = pages_.round(*shown, *season, round->round, round->skill);
                summary_["kind"] = QStringLiteral("race");
                summary_["retry"] =
                    pages_.retry(retryOffer(*round, *shown, baseOf(open_)), season->settings.mulligans);
            }
        } else if (const auto* ended = std::get_if<Ended>(&summaries_.front());
                   ended && ended->career == open_) {
            summary_ = pages_.pastSeason(*shown, static_cast<int>(shown->history.size()) - 1, true);
            summary_["kind"] = QStringLiteral("season");
        }
    }

    unfinishedPage_.clear();
    if (left_)
        if (const Career* career = careerOf(left_->career); career != nullptr && career->season) {
            const Season& s = *career->season;
            unfinishedPage_["left"] = std::max(0, s.settings.mulligans - s.mulligansUsed);
        }
    emit changed();
}

void CareerModel::add(Recorded recorded) {
    const std::string id = recorded.round.career;
    if (recorded.base)
        bases_.insert_or_assign(id, std::move(*recorded.base));
    else
        bases_.erase(id);
    summaries_.emplace_back(std::move(recorded.round));
    if (recorded.season)
        summaries_.emplace_back(Ended{id, std::move(*recorded.season)});
    open_ = id;
    commit();
}

void CareerModel::leave(const std::string& careerId, const RacePlan& plan) {
    left_ = Unfinished{careerId, plan};
    open_ = careerId;
    refresh();
}

void CareerModel::setLoading(bool loading, const QString& trouble) {
    loading_ = loading;
    trouble_ = trouble;
    emit loadingChanged();
}

void CareerModel::drives() {
    setLoading(false);
    emit driven();
}

void CareerModel::enter() {
    if (askServer_)
        askServer_();
    const CareerSave& all = save();
    if (left_)
        open_ = left_->career;
    else if (!summaries_.empty())
        open_ = std::visit([](const auto& s) { return s.career; }, summaries_.front());
    else
        open_ = all.active.value_or("");
    refresh();
}

void CareerModel::exit() {
    bases_.clear();
    refresh();
}

void CareerModel::show(const QString& id) {
    open_ = id.toStdString();
    // Opened next time too
    if (const Career* career = open(); career != nullptr && save().active != open_) {
        save().active = open_;
        commit();
        return;
    }
    refresh();
}

QVariantList CareerModel::starts(int discipline) const {
    return pages_.starts(static_cast<Discipline>(discipline));
}

bool CareerModel::begin(int discipline, const QString& series) {
    std::optional<Career> made =
        newCareer(static_cast<Discipline>(discipline), series.toStdString(), wholeContent(),
                  static_cast<std::int64_t>(QRandomGenerator::global()->bounded(1U << 31U)), now());
    if (!made)
        return false;
    open_ = made->id;
    save().put(std::move(*made));
    commit();
    return true;
}

void CareerModel::remove(const QString& id) {
    const std::string gone = id.toStdString();
    save().remove(gone);
    bases_.erase(gone);
    std::erase_if(summaries_, [&](const Summary& s) {
        return std::visit([&](const auto& one) { return one.career == gone; }, s);
    });
    commit();
}

void CareerModel::changeSeason(const QVariantMap& wish) {
    SeasonChange to;
    if (const auto length = placeIn(kLengthNames, wish["length"].toString()))
        to.length = static_cast<Length>(*length);
    if (wish.contains("circuits")) {
        to.circuits.emplace();
        for (const QString& id : wish["circuits"].toStringList())
            to.circuits->push_back(id.toStdString());
    }
    if (wish.contains("mulligans"))
        to.mulligans = wish["mulligans"].toInt();
    if (wish.contains("car"))
        to.car = wish["car"].toString().toStdString();
    change([&](Career& c) { return lcd::career::changeSeason(c, to, wholeContent(), now()); });
}

void CareerModel::changeRace(const QVariantMap& wish) {
    constexpr std::array<std::string_view, 3> kDamage{"off", "reduced", "full"};
    RaceChange to;
    if (const auto length = placeIn(kLengthNames, wish["length"].toString()))
        to.length = static_cast<Length>(*length);
    if (wish["ai"].toString() == "adaptive")
        to.following = true;
    else if (const auto level = placeIn(kLevelNames, wish["ai"].toString()))
        to.level = static_cast<Level>(*level);
    if (const auto damage = placeIn(kDamage, wish["damage"].toString()))
        to.damage = static_cast<DamageLevel>(*damage);
    if (wish.contains("grid"))
        to.grid = wish["grid"].toInt();
    if (wish.contains("qualifying"))
        to.qualifying = wish["qualifying"].toInt();
    change([&](Career& c) { return lcd::career::changeRace(c, to, now()); });
}

bool CareerModel::startSeason() {
    bool started = false;
    change([&](Career& c) { return started = lcd::career::startSeason(c, lapLengthOf, now()); });
    return started;
}

void CareerModel::chooseSeries(const QString& id) {
    change([&](Career& c) { return lcd::career::chooseSeries(c, id.toStdString(), wholeContent(), now()); });
}

QVariantMap CareerModel::series(const QString& id) const {
    const Career* shown = const_cast<CareerModel*>(this)->open();
    return shown != nullptr ? pages_.series(*shown, id.toStdString()) : QVariantMap();
}

QVariantMap CareerModel::round(int round) const {
    const Career* shown = const_cast<CareerModel*>(this)->open();
    return shown != nullptr && shown->season ? pages_.round(*shown, *shown->season, round) : QVariantMap();
}

QVariantMap CareerModel::pastSeason(int season, const QString& id) const {
    auto& all = const_cast<CareerModel*>(this)->save();
    const Career* shown = all.find(id.isEmpty() ? open_ : id.toStdString());
    return shown != nullptr ? pages_.pastSeason(*shown, season, false) : QVariantMap();
}

void CareerModel::closeSummary() {
    if (summaries_.empty())
        return;
    // Past the race just run: it can't be raced again
    if (const auto* round = std::get_if<RoundSummary>(&summaries_.front()))
        bases_.erase(round->career);
    summaries_.pop_front();
    refresh();
}

void CareerModel::retry() {
    const auto* round = summaries_.empty() ? nullptr : std::get_if<RoundSummary>(&summaries_.front());
    Career* career = round != nullptr ? save().find(round->career) : nullptr;
    if (career == nullptr || !takeRetry(*career, *round, baseOf(round->career), now()))
        return;
    const std::string id = round->career;
    bases_.erase(id);
    // The end of the season that this round had ended goes too
    std::erase_if(summaries_, [&](const Summary& s) {
        return std::visit([&](const auto& one) { return one.career == id; }, s);
    });
    commit();
}

void CareerModel::settle(bool mulligan) {
    if (!left_)
        return;
    const Unfinished left = *std::exchange(left_, std::nullopt);
    Career* career = save().find(left.career);
    if (career == nullptr)
        return refresh();
    if (mulligan && spendMulligan(*career, now()))
        return commit();
    if (std::optional<Recorded> done = fileRetirement(*career, left.plan, wholeContent(), now()))
        add(std::move(*done));
    else
        refresh();
}

void CareerModel::race() {
    if (!loading_ && career_["drivable"].toBool())
        emit raceAsked(open_);
}

void CareerModel::testDay() {
    if (!loading_ && !career_.isEmpty() && career_["missing"].toMap().isEmpty())
        emit testAsked(open_);
}

QString CareerModel::showState(const std::filesystem::path& file, const std::string& id) {
    using Json = nlohmann::json;
    std::ifstream in(file);
    const Json all = Json::parse(in, nullptr, false);
    if (!all.is_object() || !all.contains("states") || !all["states"].contains(id))
        return QStringLiteral("no such state of a career");
    const Json& state = all["states"][id];
    const std::optional<CareerSave> read = readCareers(state["save"].dump());
    if (!read)
        return QStringLiteral("not a save of careers");
    useFolder(std::nullopt);
    loose_ = *read;
    const Json& view = state["view"];
    stateView_.clear();
    for (const char* key : {"tab", "season", "hub"})
        if (view.contains(key) && view[key].is_string())
            stateView_[QString::fromLatin1(key)] = QString::fromStdString(view[key].get<std::string>());
    if (view.contains("runId") && view["runId"].is_string())
        loose_.active = view["runId"].get<std::string>();
    else
        loose_.active.reset();
    const Json& race = state["race"];
    if (race.is_object()) {
        RoundSummary round{.career = race["runId"].get<std::string>(),
                           .series = race["seriesId"].get<std::string>(),
                           .round = race["roundIndex"].get<int>(),
                           .rounds = race["rounds"].get<int>()};
        const Career* career = loose_.find(round.career);
        const std::optional<Season> season =
            career != nullptr ? seasonRaced(*career, round.series) : std::nullopt;
        if (!season || !season->rounds.at(static_cast<std::size_t>(round.round)))
            return QStringLiteral("its race isn't in its season");
        round.result = *season->rounds[static_cast<std::size_t>(round.round)];
        if (race.contains("adaptive") && race["adaptive"].is_object())
            round.skill =
                std::pair(race["adaptive"]["from"].get<double>(), race["adaptive"]["to"].get<double>());
        summaries_.emplace_back(std::move(round));
    }
    if (state["seasonEnd"].get<bool>())
        if (const Career* career = loose_.find(loose_.active.value_or(""));
            career != nullptr && !career->history.empty())
            summaries_.emplace_back(
                Ended{career->id, {career->history.back(), outcomeOf(career->history.back())}});
    if (const Json& base = state["base"]; base.is_object())
        if (std::optional<CareerSave> before = readCareers(Json{{"v", 1}, {"runs", {base["run"]}}}.dump());
            before && !before->careers.empty())
            bases_[before->careers.front().id] = {.round = base["roundIndex"].get<int>(),
                                                  .career = before->careers.front(),
                                                  .endedAt = base["ended"].get<double>()};
    if (state["unfinished"].is_string()) {
        const auto careerId = state["unfinished"].get<std::string>();
        if (const Career* career = loose_.find(careerId))
            if (const std::optional<RacePlan> plan = racePlan(*career, lapLengthOf, code_))
                left_ = Unfinished{careerId, *plan};
    }
    shown_ = true;
    enter();
    emit screenAsked();
    return {};
}

} // namespace lcd
