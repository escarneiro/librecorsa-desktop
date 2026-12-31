#include "app/race_show.hpp"

#include "content/player_settings.hpp"

namespace lcd {

void RaceShow::setCircuit(const Track& track, Ground& ground) {
    podium_.setCircuit(&track, &ground);
    update(std::nullopt, {});
}

void RaceShow::restart() {
    start_.reset();
}

void RaceShow::update(const std::optional<Frame>& frame, const PlayerSettings& settings) {
    race_ = frame ? frame->race : nullptr;
    if (frame) {
        drivers_ = frame->drivers;
        career_ = frame->career;
        round_ = frame->round;
    }
    const double seconds = frame ? frame->seconds : 0.0;
    const bool grid = race_ != nullptr && race_->phase == RaceState::Phase::Lights && !race_->formation;
    startShare_ = start_.update({.wanted = settings.startCamera && !(frame && frame->preRace),
                                 .atLights = grid,
                                 .lights = grid ? race_->lights : 0,
                                 .toLights = grid ? race_->gridFor : std::nullopt,
                                 .seconds = seconds});
    podium_.update(race_.get(), seconds, settings.fullPodium);
    const bool result = frame && frame->result;
    resultTime_ = result ? resultTime_ + seconds : 0.0;
    volume_ = frame ? hush_.update(result, seconds) : 1.0;
    if (!frame)
        hush_ = {};
    choose(result);
}

void RaceShow::choose(bool result) {
    // The result opens once it hears of the podium's end: not a frame of the driver's view between them
    const bool over = podium_.stage() == Podium::Stage::Done &&
                      (told_ == Podium::Stage::Shot || told_ == Podium::Stage::Board);
    films_ = podium_.shows()  ? Films::Podium
             : startShare_    ? Films::Start
             : result || over ? Films::Result
                              : Films::Nothing;
    if (podium_.stage() != told_) {
        told_ = podium_.stage();
        emit podiumChanged();
    }
    showBoard();
    if (podium_.stage() == Podium::Stage::Board)
        emit boardTimeChanged();
}

void RaceShow::skip() {
    if (!podium_.skip())
        return;
    choose(false);
}

QString RaceShow::podiumStage() const {
    switch (podium_.stage()) {
    case Podium::Stage::Waits:
        return QStringLiteral("waits");
    case Podium::Stage::Shot:
        return QStringLiteral("cars");
    case Podium::Stage::Board:
        return QStringLiteral("board");
    case Podium::Stage::None:
    case Podium::Stage::Done:
        break;
    }
    return {};
}

QVariantList RaceShow::places() const {
    QVariantList out;
    for (const PodiumPlace& it : podium_.places()) {
        QVariantMap row = drivers_.driver(it.car);
        row["position"] = it.position;
        out.append(row);
    }
    return out;
}

void RaceShow::showBoard() {
    hud::PodiumBoard now;
    if (podium_.stage() == Podium::Stage::Board && race_ != nullptr)
        now = hud::podiumBoard(race_->results, race_->closed);
    if (now == board_ && career_ == shownCareer_)
        return;
    shownCareer_ = career_;
    board_ = std::move(now);
    shownBoard_.clear();
    if (!board_.podium.empty()) {
        using Tone = hud::ResultSheet::Row::Tone;
        const auto rows = [&](const std::vector<hud::PodiumBoard::Row>& of) {
            QVariantList out;
            for (const hud::PodiumBoard::Row& it : of) {
                QVariantMap row = drivers_.driver(it.car);
                row["position"] = it.position;
                row["gap"] = QString::fromStdString(it.gap);
                row["tone"] = it.tone == Tone::Lost      ? QStringLiteral("lost")
                              : it.tone == Tone::Running ? QStringLiteral("running")
                              : it.tone == Tone::Lapped  ? QStringLiteral("lapped")
                                                         : QStringLiteral("plain");
                out.append(row);
            }
            return out;
        };
        shownBoard_ = {{"podium", rows(board_.podium)},
                       {"rest", rows(board_.rest)},
                       {"apart", board_.playerApart},
                       {"laps", race_->laps.value_or(0)},
                       {"round", round_}};
        if (board_.fastest) {
            QVariantMap fastest = drivers_.driver(board_.fastest->car);
            fastest["lap"] = QString::fromStdString(board_.fastest->lap);
            shownBoard_["fastest"] = fastest;
        }
        if (career_) {
            const auto points = [](int n, const char* more) {
                return QString::number(n) + QLatin1String(n == 1 ? " pt" : " pts") + QLatin1String(more);
            };
            QVariantMap championship{{"scored", career_->points > 0 ? "+" + points(career_->points, "")
                                                                    : QStringLiteral("No points")},
                                     {"total", points(career_->total, " total")}};
            if (career_->place) {
                championship["place"] = QStringLiteral("Championship P%1").arg(*career_->place);
                championship["moved"] = career_->was.value_or(*career_->place) - *career_->place;
            }
            shownBoard_["championship"] = championship;
        }
    }
    emit boardChanged();
}

ShowView RaceShow::view(const Vector3& at, const Quaternion& turn, double aspect, double haze) {
    if (films_ == Films::Podium)
        if (const std::optional<ShowView> view = podium_.view(aspect, haze))
            return *view;
    return films_ == Films::Start ? startOrbit(startShare_.value_or(0.0), at, turn)
                                  : resultsOrbit(resultTime_, at, turn);
}

} // namespace lcd
