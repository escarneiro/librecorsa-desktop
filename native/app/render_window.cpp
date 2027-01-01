#include "app/render_window.hpp"

#include "app/focus_nav.hpp"

#include "app/screen_painter.hpp"
#include "app/title_content.hpp"
#include "app/ui_cues.hpp"
#include "input/controls.hpp"

#include <QKeyEvent>
#include <QPlatformSurfaceEvent>

#include <chrono>
#include <QScreen>
#include <QVulkanInstance>

#include <cstdio>
#include <exception>
#include <stdexcept>
#include <tuple>
#include <utility>

namespace lcd {

namespace {

/// The gamepads fly the camera with them, so they move no cursor
std::vector<InputDevice> withoutSticks(std::vector<InputDevice> devices) {
    for (InputDevice& device : devices)
        if (device.gamepad)
            for (InputAxis& axis : device.axes)
                axis.value = 0.0;
    return devices;
}

/// A little above the screen's rate, so that presenting sets the pace wherever it does its job
constexpr double kOverScreenRate = 1.03;
constexpr double kUsualScreenRate = 60.0;
/// How much the scene is blurred behind glass, in the interface's units: the web's `.lc-glass`, whose
/// `blur(20px)` is a standard deviation
constexpr double kGlassBlur = 20.0;

GraphicsChoice graphicsChoiceOf(const PlayerSettings& settings) {
    using Quality = GraphicsChoice::Quality;
    return {settings.quality == "low"      ? Quality::Low
            : settings.quality == "medium" ? Quality::Medium
                                           : Quality::High,
            settings.renderScale, settings.sharpLow, settings.sharpen, settings.roadBlur};
}

ShownCar shownCar(const LoadedCar& car) {
    return {car.model, car.paint, car.mirrors, car.glass, !car.wipers.blades().empty()};
}

ShownCircuit shownCircuit(const LoadedTrack& track) {
    return {track.scenery, track.road, track.crowd, track.beside};
}

/// As the model itself is painted, which takes no room on the card besides
LiveryPaint plainPaint(const LoadedCar& car) {
    return readLivery(car.liverySlots, std::nullopt);
}

std::vector<ShownFieldCar> shownField(const std::vector<LoadedFieldCar>& field) {
    std::vector<ShownFieldCar> out;
    for (const LoadedFieldCar& kind : field) {
        ShownFieldCar& shown = out.emplace_back(kind.own ? &kind.own->model : nullptr, kind.levels,
                                                std::vector<const LiveryPaint*>());
        for (const LiveryPaint& paint : kind.paints)
            shown.paints.push_back(&paint);
    }
    return out;
}

} // namespace

namespace {

std::unique_ptr<CarRig> rigOf(const LoadedCar& car) {
    const CarData data = car.data.value_or(CarData{});
    return std::make_unique<CarRig>(car.model, car.seat, data.wheelLock, shapeOf(data).middle,
                                    car.mod ? car.mod->look : CarLook{});
}

std::vector<std::unique_ptr<CarRig>> rigsOf(const std::vector<LoadedFieldCar>& field) {
    std::vector<std::unique_ptr<CarRig>> out;
    for (const LoadedFieldCar& kind : field)
        out.push_back(kind.own ? rigOf(*kind.own) : nullptr);
    return out;
}

bool samePlace(const std::filesystem::path& a, const std::filesystem::path& b) {
    std::error_code e;
    return !a.empty() && !b.empty() && std::filesystem::equivalent(a, b, e);
}

} // namespace

RenderWindow::RenderWindow(QVulkanInstance& instance, std::shared_ptr<const GameContent> game, LoadedCar car,
                           LoadedTrack track, Recording recording)
    : game_(std::move(game)), car_(std::make_unique<LoadedCar>(std::move(car))), rig_(rigOf(*car_)),
      track_(std::make_unique<LoadedTrack>(std::move(track))), recording_(std::move(recording)),
      scene_(track_->track, *rig_, {}, std::nullopt) {
    ghostPaint_ = plainPaint(*car_);
    scene_.setGameContent(game_);
    scene_.setContent(content());
    QObject::connect(&scene_, &SceneControls::loadAsked, this,
                     [this](const QString& carId, const QString& trackId) {
                         ask(carId.toStdString(), trackId.toStdString());
                     });
    QObject::connect(&scene_, &SceneControls::fieldAsked, this,
                     [this](int cars) { askField(static_cast<std::size_t>(cars)); });
    QObject::connect(&scene_, &SceneControls::ghostCarAsked, this,
                     [this](const QString& carId) { askGhost(carId.toStdString()); });
    setSurfaceType(QSurface::VulkanSurface);
    setVulkanInstance(&instance);
    nextFrame_.setSingleShot(true);
    nextFrame_.setTimerType(Qt::PreciseTimer);
    QObject::connect(&nextFrame_, &QTimer::timeout, this, &QWindow::requestUpdate);
    QObject::connect(&scene_, &SceneControls::settingsChanged, this, [this] {
        followSettings();
        followLivery();
        UiCues::instance().follow(scene_.settings().audio);
        scene_.music().follow(scene_.settings().audio);
    });
    UiCues::instance().listenWhile(
        [this] { return !scene_.live() || scene_.paused() || scene_.replaying(); });
    QObject::connect(this, &QWindow::windowStateChanged, this, [this] { windowStateChanged(); });
}

void RenderWindow::showAsKept(std::optional<bool> fullscreen) {
    keptMode_ = scene_.settings().windowMode;
    const bool full = fullscreen.value_or(keptMode_ == "fullscreen");
    if (full)
        firstWindowedSize_ = size();
    applyWindowMode(full);
    if (!wantFullscreen_) {
        show();
        // A window opened as it was asked for: no state change comes to say so
        reached_ = true;
    }
}

void RenderWindow::switchWindowMode() {
    applyWindowMode(!wantFullscreen_);
    keepWindowMode(wantFullscreen_);
}

void RenderWindow::applyWindowMode(bool fullscreen) {
    const bool now = windowStates().testFlag(Qt::WindowFullScreen);
    if (fullscreen && !now)
        windowedStates_ = windowStates() & ~Qt::WindowFullScreen;
    wantFullscreen_ = fullscreen;
    reached_ = fullscreen == now && isVisible();
    if (fullscreen)
        showFullScreen();
    else if (now)
        setWindowStates(windowedStates_);
}

void RenderWindow::followSettings() {
    const std::string& mode = scene_.settings().windowMode;
    if (mode == keptMode_)
        return;
    keptMode_ = mode;
    if ((mode == "fullscreen") != wantFullscreen_)
        applyWindowMode(mode == "fullscreen");
}

void RenderWindow::keepWindowMode(bool fullscreen) {
    keptMode_ = fullscreen ? "fullscreen" : "windowed";
    if (scene_.settings().windowMode == keptMode_)
        return;
    PlayerSettings next = scene_.settings();
    next.windowMode = keptMode_;
    scene_.changeSettings(next);
}

void RenderWindow::windowStateChanged() {
    const bool now = windowStates().testFlag(Qt::WindowFullScreen);
    if (!now && firstWindowedSize_.isValid()) {
        QRect place(QPoint(), firstWindowedSize_);
        place.moveCenter(screen()->availableGeometry().center());
        firstWindowedSize_ = {};
        setGeometry(place);
    }
    if (now == wantFullscreen_) {
        reached_ = true;
    } else if (reached_) {
        // Not ours: the desktop's own control (a title bar button, its shortcut) took it in or out
        wantFullscreen_ = now;
        if (!now)
            windowedStates_ = windowStates();
        keepWindowMode(now);
    }
}

// Before QWindow's destructor takes the surface away. The interface goes first: it draws with the renderer's
// device.
RenderWindow::~RenderWindow() {
    scene_.music().close();
    UiCues::instance().close();
}

SceneControls::Content RenderWindow::content() const {
    const ContentTrack* listed = game_ ? game_->track(track_->id) : nullptr;
    const bool recorded = samePlace(car_->file, recording_.car) && samePlace(track_->file, recording_.track);
    // A race's cars are the race's only
    const bool practises = fieldWish_ == practiceWish_;
    return {.track = &track_->track,
            .ground = track_->ground.get(),
            .walls = track_->walls.get(),
            .startLamps = &track_->startLamps,
            .flagPanels = &track_->flagPanels,
            .stations = track_->stations ? &*track_->stations : nullptr,
            .car = rig_.get(),
            .dash = &car_->dash,
            .wheels = &car_->wheels,
            .standIn = car_->standIn ? &*car_->standIn : nullptr,
            .mirrors = &car_->mirrors,
            .glass = &car_->glass,
            .wipers = &car_->wipers,
            .extras = &car_->extras,
            .dents = &car_->dents,
            .headlamps = &car_->headlamps,
            .carClass = car_->mod ? car_->mod->classId : "road",
            .data = car_->data,
            .recording = recorded ? recording_.file : std::filesystem::path(),
            .carId = car_->id,
            .trackId = track_->id,
            .shown = titleContent(track_->track, listed, car_->file, car_->mod,
                                  game_ ? game_->car(car_->id) : nullptr),
            .sound = car_->data ? car_->sound : nullptr,
            .soundSource = car_->soundSource,
            .others = practises ? others() : std::vector<OtherCars::Kind>(),
            .otherCars = practises ? fieldWish_.cars : 0,
            .othersApart = fieldWish_.apart,
            .ghost = ghostBody()};
}

std::vector<OtherCars::Kind> RenderWindow::others() const {
    return kindsOf(field_, fieldRigs_);
}

std::vector<OtherCars::Kind> RenderWindow::kindsOf(const std::vector<LoadedFieldCar>& field,
                                                   const std::vector<std::unique_ptr<CarRig>>& rigs) const {
    std::vector<OtherCars::Kind> out;
    for (std::size_t i = 0; i < field.size(); i++) {
        const LoadedFieldCar& kind = field[i];
        OtherCars::Kind& other =
            out.emplace_back(kind.own ? kind.own.get() : car_.get(), kind.own ? rigs[i].get() : rig_.get(),
                             std::vector<std::vector<std::size_t>>());
        for (const LiveryPaint& paint : kind.paints)
            other.hidden.push_back(paint.hidden);
    }
    return out;
}

std::vector<ShownFieldCar> RenderWindow::shownCars(const std::vector<LoadedFieldCar>& field,
                                                   const LiveryPaint& ghost,
                                                   const LoadedCar* ghostCar) const {
    static const CarLevels kAlwaysWhole;
    std::vector<ShownFieldCar> out = shownField(field);
    out.push_back({ghostCar != nullptr ? &ghostCar->model : nullptr, kAlwaysWhole, {&ghost}});
    return out;
}

GhostCar::Body RenderWindow::ghostBody() const {
    return {.car = ghost_.car ? ghost_.car.get() : car_.get(),
            .rig = ghost_.car ? ghost_.rig.get() : rig_.get(),
            .kind = field_.size()};
}

void RenderWindow::askGhost(const std::string& carId) {
    ghostWanted_ = carId == car_->id ? std::string() : carId;
    const std::string shown = ghost_.car ? ghost_.car->id : std::string();
    const ContentCar* listed = game_ && !ghostWanted_.empty() ? game_->car(ghostWanted_) : nullptr;
    // The one it has does until another is there
    if (listed == nullptr || ghostWanted_ == shown || ghostLoading_.valid())
        return;
    ghostReading_ = ghostWanted_;
    ghostLoading_ = std::async(std::launch::async, [file = listed->model, id = listed->id] {
        try {
            return std::make_unique<LoadedCar>(loadCar(file, id));
        } catch (const std::exception& e) {
            std::fprintf(stderr, "The ghost's car can't be read: %s\n", e.what());
            return std::unique_ptr<LoadedCar>();
        }
    });
}

void RenderWindow::finishGhost() {
    using namespace std::chrono_literals;
    const auto show = [&](std::unique_ptr<LoadedCar> car) {
        GhostModel next;
        if (car)
            next = {std::move(car), nullptr};
        if (next.car)
            next.rig = rigOf(*next.car);
        LiveryPaint paint = plainPaint(next.car ? *next.car : *car_);
        try {
            if (renderer_)
                renderer_->setModels(shownCar(*car_), shownCircuit(*track_),
                                     shownCars(field_, paint, next.car.get()));
        } catch (const std::exception& e) {
            std::fprintf(stderr, "The ghost's car can't be shown: %s\n", e.what());
            return;
        }
        std::swap(ghost_, next);
        ghostPaint_ = std::move(paint);
        scene_.setGhostBody(ghostBody());
    };
    if (ghostLoading_.valid() && ghostLoading_.wait_for(0s) == std::future_status::ready) {
        std::unique_ptr<LoadedCar> car = ghostLoading_.get();
        // Unless another is wanted by now
        if (ghostReading_ != ghostWanted_)
            askGhost(ghostWanted_);
        else if (car)
            show(std::move(car));
    } else if (ghostWanted_.empty() && ghost_.car) {
        show(nullptr);
    }
}

void RenderWindow::followOnline() {
    using namespace std::chrono_literals;
    const std::vector<net::SharedRoad::Look> wanted = scene_.onlineLooks();
    if (onlineLoading_.valid()) {
        if (onlineLoading_.wait_for(0s) != std::future_status::ready)
            return;
        std::optional<LoadedOnline> loaded = onlineLoading_.get();
        onlineLooks_ = std::move(onlineReading_);
        onlineBeside_ = onlineReadingBeside_;
        // Unless the player changed cars or left the room meanwhile
        if (loaded && onlineBeside_ == car_->id && !wanted.empty()) {
            std::vector<std::unique_ptr<CarRig>> rigs = rigsOf(loaded->field);
            try {
                if (renderer_)
                    renderer_->setModels(shownCar(*car_), shownCircuit(*track_),
                                         shownCars(loaded->field, ghostPaint_, ghost_.car.get()));
            } catch (const std::exception& e) {
                std::fprintf(stderr, "Another player's car can't be shown: %s\n", e.what());
                return;
            }
            std::vector<OtherCars::Worn> worn;
            for (const auto& [kind, paint] : loaded->worn)
                worn.push_back({kind, paint});
            // The scene lets go of the last ones first
            scene_.setOnlineCars(kindsOf(loaded->field, rigs), worn, loaded->theirs);
            std::swap(field_, loaded->field);
            std::swap(fieldRigs_, rigs);
            // Not a race's or practice's any more
            fieldWish_ = {};
            scene_.setGhostBody(ghostBody());
            return;
        }
    }
    if (wanted.empty())
        onlineLooks_.clear();
    if (wanted.empty() || loading_.valid() || (wanted == onlineLooks_ && onlineBeside_ == car_->id))
        return;
    onlineReading_ = wanted;
    onlineReadingBeside_ = car_->id;
    std::vector<std::shared_ptr<const LoadedCar>> before;
    for (const LoadedFieldCar& kind : field_)
        before.push_back(kind.own);
    // The car shown stays while this reads: `finishLoading` waits for it
    onlineLoading_ = std::async(std::launch::async, [wanted, before, game = game_, shown = car_.get()] {
        try {
            return std::optional(loadOnline(wanted, *game, *shown, before));
        } catch (const std::exception& e) {
            std::fprintf(stderr, "Another player's car can't be read: %s\n", e.what());
            return std::optional<LoadedOnline>();
        }
    });
}

void RenderWindow::setField(FieldWish wish) {
    std::vector<LoadedFieldCar> field = loadField(wish, *game_, *car_);
    std::vector<std::unique_ptr<CarRig>> rigs = rigsOf(field);
    if (renderer_)
        renderer_->setModels(shownCar(*car_), shownCircuit(*track_),
                             shownCars(field, ghostPaint_, ghost_.car.get()));
    std::swap(field_, field);
    std::swap(fieldRigs_, rigs);
    practiceWish_ = fieldWish_ = std::move(wish);
    scene_.setContent(content());
}

void RenderWindow::ask(const std::string& carId, const std::string& trackId) {
    if (!carId.empty())
        wantCar_ = carId;
    if (!trackId.empty())
        wantTrack_ = trackId;
    startLoading();
}

void RenderWindow::askField(std::size_t cars) {
    const FieldWish wish{.cars = cars, .ids = {}};
    if (!loading_.valid() && wish == fieldWish_) {
        scene_.setOthers(others(), cars);
        scene_.raceReady();
        return;
    }
    wantField_ = wish;
    startLoading();
    // It starts once they are there
    scene_.startRace();
}

void RenderWindow::startLoading() {
    if (loading_.valid())
        return;
    // What is shown already needs no loading
    if (wantCar_ == car_->id)
        wantCar_.clear();
    if (wantTrack_ == track_->id)
        wantTrack_.clear();
    const ContentCar* car = game_ && !wantCar_.empty() ? game_->car(wantCar_) : nullptr;
    const ContentTrack* track = game_ && !wantTrack_.empty() ? game_->track(wantTrack_) : nullptr;
    wantCar_.clear();
    wantTrack_.clear();
    // A new car gets its own field, and a race asks for its cars again
    std::optional<FieldWish> field = std::exchange(wantField_, std::nullopt);
    if (car != nullptr)
        field = practiceWish_;
    if (car == nullptr && track == nullptr && !field)
        return;
    std::optional<std::tuple<std::filesystem::path, std::string, WornLivery>> carFile;
    std::optional<std::tuple<std::filesystem::path, std::string, std::filesystem::path>> trackFile;
    if (car != nullptr)
        carFile.emplace(car->model, car->id, wornLivery(*car, scene_.settings().carSkins));
    if (track != nullptr)
        trackFile.emplace(track->data, track->id, track->package);
    scene_.setLoading(true);
    loading_ = std::async(std::launch::async, [carFile, trackFile, game = game_, field, shown = car_.get()] {
        Loaded out;
        try {
            if (carFile)
                out.car.emplace(std::apply(loadCar, *carFile));
            // The car shown stays while this loads: `finishLoading` changes it
            if (field)
                out.field = loadField(*field, *game, out.car ? *out.car : *shown);
            out.wish = field;
            if (trackFile)
                out.track.emplace(std::apply(loadTrackScene, *trackFile));
        } catch (const std::exception& e) {
            out = {};
            out.problem = e.what();
        }
        return out;
    });
}

void RenderWindow::finishLoading() {
    using namespace std::chrono_literals;
    if (!loading_.valid() || loading_.wait_for(0s) != std::future_status::ready || onlineLoading_.valid())
        return;
    Loaded loaded = loading_.get();
    if (!loaded.problem.empty()) {
        std::fprintf(stderr, "%s\n", loaded.problem.c_str());
        scene_.setLoading(false, QString::fromStdString(loaded.problem));
        startLoading();
        if (!loading_.valid())
            scene_.loaded();
        return;
    }
    auto car = loaded.car ? std::make_unique<LoadedCar>(std::move(*loaded.car)) : nullptr;
    auto track = loaded.track ? std::make_unique<LoadedTrack>(std::move(*loaded.track)) : nullptr;
    auto rig = car ? rigOf(*car) : nullptr;
    auto fieldRigs = rigsOf(loaded.field);
    // A new car is its own ghost
    LiveryPaint ghostPaint = car ? plainPaint(*car) : LiveryPaint();
    GhostModel ghost;
    try {
        // Onto the card first: if that fails, what is shown stays
        if (renderer_)
            renderer_->setModels(shownCar(car ? *car : *car_), shownCircuit(track ? *track : *track_),
                                 shownCars(loaded.wish ? loaded.field : field_,
                                           car ? ghostPaint : ghostPaint_, car ? nullptr : ghost_.car.get()));
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s\n", e.what());
        scene_.setLoading(false, QString::fromUtf8(e.what()));
        startLoading();
        if (!loading_.valid())
            scene_.loaded();
        return;
    }
    if (car) {
        for (const std::string& note : car->notes)
            std::fprintf(stderr, "%s\n", note.c_str());
        std::swap(car_, car);
        std::swap(rig_, rig);
        std::swap(ghost_, ghost);
        ghostPaint_ = std::move(ghostPaint);
        ghostWanted_.clear();
    }
    if (loaded.wish) {
        std::swap(field_, loaded.field);
        std::swap(fieldRigs_, fieldRigs);
        fieldWish_ = *loaded.wish;
    }
    if (track)
        std::swap(track_, track);
    // The scene lets go of the last ones here, before they go at the end of this
    if (car || track)
        scene_.setContent(content());
    else
        scene_.setOthers({}, 0);
    scene_.setGhostBody(ghostBody());
    scene_.setLoading(false);
    startLoading();
    // Its livery may have been changed while it was loading
    followLivery();
    if (!loading_.valid())
        scene_.loaded();
}

void RenderWindow::followLivery() {
    const ContentCar* listed = game_ ? game_->car(car_->id) : nullptr;
    if (listed == nullptr || painting_.valid())
        return;
    const WornLivery wanted = wornLivery(*listed, scene_.settings().carSkins);
    if (wanted.id == car_->skin)
        return;
    paintingCar_ = car_->id;
    paintingSkin_ = wanted.id;
    painting_ = std::async(std::launch::async, readLivery, car_->liverySlots, wanted.livery);
}

void RenderWindow::finishLivery() {
    using namespace std::chrono_literals;
    if (!painting_.valid() || painting_.wait_for(0s) != std::future_status::ready)
        return;
    LiveryPaint paint = painting_.get();
    // Unless another car came meanwhile
    if (paintingCar_ == car_->id) {
        // Counts as worn even if it can't be put on, or it would be tried again and again
        car_->skin = paintingSkin_;
        for (const std::string& note : paint.notes)
            std::fprintf(stderr, "%s\n", note.c_str());
        try {
            if (renderer_)
                renderer_->setPaint(paint);
            car_->paint = std::move(paint);
        } catch (const std::exception& e) {
            std::fprintf(stderr, "The livery can't be put on: %s\n", e.what());
        }
    }
    followLivery();
}

QObject* RenderWindow::focusObject() const {
    return overlay_ ? overlay_->focusObject() : QWindow::focusObject();
}

void RenderWindow::exposeEvent(QExposeEvent* /*event*/) {
    if (isExposed())
        requestUpdate();
    else
        force_.stop("Stopped: the window was hidden");
}

bool RenderWindow::event(QEvent* event) {
    if (force_.running()) {
        // Before anything else has a say in it
        switch (event->type()) {
        case QEvent::KeyPress:
        case QEvent::MouseButtonPress:
        case QEvent::MouseButtonDblClick:
        case QEvent::TouchBegin:
            force_.stop("Stopped");
            return true;
        // The keys to stop it with would go elsewhere
        case QEvent::FocusOut:
            force_.stop("Stopped: another window has the keyboard");
            break;
        case QEvent::Close:
            force_.stop("Stopped");
            break;
        default:
            break;
        }
    }
    // A key being chosen in the settings goes to its action, and does nothing else
    if (event->type() == QEvent::KeyPress) {
        const auto& press = *static_cast<QKeyEvent*>(event);
        if (scene_.bindings().waits()) {
            scene_.noteKey(press);
            scene_.bindings().takeKey(press);
            return true;
        }
        if (scene_.bindings().calibrates() && press.key() == Qt::Key_Escape) {
            scene_.bindings().cancel();
            return true;
        }
    }
    // F11 or Alt+Enter, anywhere: before the interface or the scene has a say
    if (event->type() == QEvent::KeyPress) {
        const auto* key = static_cast<QKeyEvent*>(event);
        const bool altEnter = (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) &&
                              key->modifiers().testFlag(Qt::AltModifier);
        if (key->key() == Qt::Key_F11 || altEnter) {
            if (!key->isAutoRepeat())
                switchWindowMode();
            return true;
        }
    }
    if (event->type() == QEvent::KeyPress || event->type() == QEvent::KeyRelease) {
        scene_.noteKey(*static_cast<QKeyEvent*>(event));
        // The free camera's before the replay's and the car's
        if (event->type() == QEvent::KeyPress && scene_.flyKey(*static_cast<QKeyEvent*>(event)))
            return true;
        // A replay's own keys, before a button of its bar that has the focus
        if (event->type() == QEvent::KeyPress && scene_.replayKey(*static_cast<QKeyEvent*>(event)))
            return true;
        if (event->type() == QEvent::KeyPress && scene_.watchKey(*static_cast<QKeyEvent*>(event)))
            return true;
        // While the player drives every key is the car's: the interface would move its focus with Tab and the
        // arrows
        if (event->type() == QEvent::KeyPress && scene_.takesKeys()) {
            scene_.handle(event);
            return true;
        }
        // A key may be let go where it wasn't pressed
        if (event->type() == QEvent::KeyRelease && scene_.live()) {
            if (overlay_)
                overlay_->deliver(event);
            scene_.handle(event);
            return true;
        }
    }
    switch (event->type()) {
    case QEvent::UpdateRequest:
        drawFrame();
        return true;
    case QEvent::PlatformSurface:
        if (renderer_ && static_cast<QPlatformSurfaceEvent*>(event)->surfaceEventType() ==
                             QPlatformSurfaceEvent::SurfaceAboutToBeDestroyed)
            renderer_->detach();
        break;
    // The interface has the first choice; the scene gets what is left
    case QEvent::MouseButtonPress:
    case QEvent::MouseButtonDblClick: {
        const bool taken = overlay_ && overlay_->deliver(event);
        sceneHasMouse_ = !taken;
        if (!taken)
            scene_.handle(event);
        return true;
    }
    // Whoever got the press gets the rest until the button is let go: Qt calls these taken even where nothing
    // in the interface wanted them
    case QEvent::MouseMove:
    case QEvent::MouseButtonRelease:
        if (overlay_)
            overlay_->deliver(event);
        if (sceneHasMouse_)
            scene_.handle(event);
        if (event->type() == QEvent::MouseButtonRelease)
            sceneHasMouse_ = false;
        return true;
    case QEvent::Wheel:
    case QEvent::KeyPress:
    case QEvent::KeyRelease:
    case QEvent::TouchBegin:
    case QEvent::TouchUpdate:
    case QEvent::TouchEnd:
    case QEvent::TouchCancel:
        if (!overlay_ || !overlay_->deliver(event))
            scene_.handle(event);
        return true;
    // Both want to know
    case QEvent::FocusIn:
    case QEvent::FocusOut:
    case QEvent::Enter:
    case QEvent::Leave:
        if (overlay_)
            overlay_->deliver(event);
        scene_.handle(event);
        break;
    default:
        break;
    }
    return QWindow::event(event);
}

bool RenderWindow::tryDrawFrame() {
    if (!renderer_ || !renderer_->attached()) {
        const VkSurfaceKHR surface = QVulkanInstance::surfaceForWindow(this);
        if (surface == VK_NULL_HANDLE)
            throw std::runtime_error("Qt gave the window no Vulkan surface");
        if (renderer_)
            renderer_->attach(surface);
        else
            renderer_ = std::make_unique<Renderer>(vulkanInstance()->vkInstance(), surface, shownCar(*car_),
                                                   shownCircuit(*track_),
                                                   shownCars(field_, ghostPaint_, ghost_.car.get()));
        renderer_->onPicture = [this](std::span<const std::byte> rgba) { scene_.clip().take(rgba); };
    }
    finishLoading();
    finishLivery();
    finishGhost();
    followOnline();
    if (!overlay_) {
        overlay_ = std::make_unique<QmlOverlay>(*this, *renderer_, page_, pageProperties_, scene_, input_,
                                                sound_, force_);
        // The window may have got the keyboard before there was anything to give it to
        if (isActive()) {
            QFocusEvent focus(QEvent::FocusIn);
            overlay_->deliver(&focus);
        }
    }
    // Qt's sizes are in units that the screen's scaling multiplies
    const QSize pixels = (QSizeF(size()) * devicePixelRatio()).toSize();
    const GraphicsChoice choice = graphics_.value_or(graphicsChoiceOf(scene_.settings()));
    GraphicsPlan plan = graphicsPlan(choice, devicePixelRatio());
    plan.shadows = shadows_.value_or(plan.shadows);
    renderer_->setGraphics(plan);
    if (!renderer_->resize(
            {static_cast<std::uint32_t>(pixels.width()), static_cast<std::uint32_t>(pixels.height())}))
        return false;
    input_.update();
    // The settings as well: those read at the start come without a change
    UiCues::instance().follow(scene_.settings().audio);
    UiCues::instance().update();
    scene_.followMusic();
    // The game has this frame's buttons before the menus act on them: Start on the title screen starts the car,
    // and the game must see that press as held already, not as a new one that pauses it
    scene_.setGamepad(readPad(input_.all()));
    const WheelSettings& bound = scene_.settings().wheel;
    scene_.setWheel(readWheel(input_.all(), bound.axes));
    scene_.setDeviceButtons(readButtons(input_.all(), bound.buttons, bound.axes.handbrake));
    const double nowMs =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch())
            .count();
    scene_.bindings().update(input_.all(), nowMs);
    Navigation::instance().hold(scene_.bindings().holdsMenus());
    if (overlay_)
        overlay_->menuPads(scene_.fliesCamera() ? withoutSticks(input_.all()) : input_.all(), nowMs);
    force_.update(bound.axes);
    scene_.setWheelBusy(force_.running());
    sound_.update();
    ClipModel& clip = scene_.clip();
    clip.setShown(pixels.height());
    if (clip.waits()) {
        if (clip.drawnAll())
            renderer_->finishPictures();
        scene_.steer();
        return false;
    }
    // A clip is drawn as fast as it can be
    pacer_.setCap(scene_.settings().fpsCap);
    if (!clip.running() && !pacer_.shouldDraw(std::chrono::duration<double, std::milli>(
                                                  std::chrono::steady_clock::now().time_since_epoch())
                                                  .count())) {
        scene_.steer();
        return false;
    }
    overlay_->update();
    renderer_->setGlass(overlay_->glass(), static_cast<float>(kGlassBlur * devicePixelRatio()));
    scene_.setPicture({.width = double(width()),
                       .height = double(height()),
                       .pixelRatio = devicePixelRatio(),
                       .quality = choice.quality});
    SceneState scene = scene_.state();
    // The parts that other liveries show
    scene.carHidden.insert(scene.carHidden.end(), car_->paint.hidden.begin(), car_->paint.hidden.end());
    for (const CarDash::Change& screen : scene_.takeScreens())
        renderer_->setCarPicture(screen.texture, paintScreen(screen));
    if (const auto size = clip.wanted())
        scene.keep = {static_cast<std::uint32_t>(size->width), static_cast<std::uint32_t>(size->height)};
    const std::uint64_t before = renderer_->framesDrawn();
    const bool shown = renderer_->drawFrame(scene);
    if (renderer_->framesDrawn() != before)
        scene_.keepClipSound();
    else
        clip.wasLost();
    return shown;
}

void RenderWindow::drawFrame() {
    if (failed_ || !isExposed())
        return;
    try {
        if (tryDrawFrame()) {
            vulkanInstance()->presentQueued(this);
            if (const auto text = usage_.frame(scene_.usageShown(), renderer_->gpuMilliseconds(),
                                               renderer_->device().pciAddress()))
                scene_.setUsage(QString::fromStdString(*text));
            if (onFrame)
                onFrame();
        }
    } catch (const std::exception& e) {
        failed_ = true;
        force_.stop("Stopped");
        if (onError)
            onError(QString::fromUtf8(e.what()));
        return;
    }
    scheduleFrame();
}

void RenderWindow::scheduleFrame() {
    const double screenRate = screen() != nullptr ? screen()->refreshRate() : 0.0;
    const double rate = (screenRate > 0.0 ? screenRate : kUsualScreenRate) * kOverScreenRate;
    nextFrame_.start(limiter_.afterFrame(frameTicks(rate, pacer_.cap())));
}

void RenderWindow::setGameContent(std::shared_ptr<const GameContent> game) {
    game_ = std::move(game);
    scene_.setGameContent(game_);
}

} // namespace lcd
