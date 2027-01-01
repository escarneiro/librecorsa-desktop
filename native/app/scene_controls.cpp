#include "app/scene_controls.hpp"

#include "app/key_codes.hpp"
#include "app/title_content.hpp"
#include "app/ui_cues.hpp"
#include "content/driver_name.hpp"
#include "content/shadow_casters.hpp"
#include "content/standing_car.hpp"
#include "input/driving_settings.hpp"
#include "input/free_look.hpp"
#include "net/room_weather.hpp"
#include "sim/other_physics.hpp"
#include "sim/setup_sheet.hpp"

#include "v4/vehicle_link.hpp"

#include <QDateTime>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QRandomGenerator>
#include <QStandardPaths>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <exception>
#include <numbers>
#include <random>
#include <utility>

namespace lcd {

namespace {

/// Of `DrivingControls::Device`
constexpr std::array kDeviceNames{"", "keyboard", "controller", "wheel"};
constexpr double kTurn = 2.0 * std::numbers::pi;
/// A drive's start, if nothing says otherwise: midday
constexpr double kUsualHour = 14.0;
constexpr double kSpinPerSecond = kTurn / 24.0;
constexpr double kPerPixel = 0.006;
constexpr double kPerKey = kTurn / 72.0;
/// Short of straight up, and a little from below
constexpr double kHighest = 1.5;
constexpr double kLowest = -0.3;
constexpr double kNearest = 1.5;
constexpr double kFarthest = 1500.0;
/// Over the car's and the road's origins
constexpr float kCarMiddle = 0.6F;
constexpr float kOverRoad = 1.0F;
/// 60 m/s: the Test Pad in half a minute
constexpr double kFlightSpeed = 60.0;
/// Closer for each click of the mouse wheel
constexpr double kZoom = 1.12;
/// Qt's count for one click
constexpr double kWheelClick = 120.0;
constexpr double kPerDegree = std::numbers::pi / 180.0;
/// Of time that the controls count for one frame (s): the car makes up for no more after a stop
constexpr double kLongestFrame = 0.25;
/// For framing a car without physics on the title screen (m)
constexpr double kUsualWheelbase = 2.6;
/// The brake lamps light from here, 0 to 1 of the pedal
constexpr double kBraking = 0.05;
/// A wheel with less on it doesn't press water out of the road (N)
constexpr double kPresses = 100.0;
/// As the web version's bridge to a wheel: all of its force, from nothing to all in 12 ms at the most
constexpr ForceLimits kDrivingForce{1.0, 85.0};

Vec3 single(const Vector3& v) {
    return {static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z)};
}

/// Seen from above: 0 is +z, a quarter turn +x
double headingOf(const Vector3& way) {
    return std::atan2(way.x, way.z);
}

} // namespace

SceneControls::SceneControls(const Track& track, const CarRig& car, std::filesystem::path recording,
                             std::optional<CarData> data)
    : track_(&track), rig_(&car), recordingFile_(std::move(recording)), data_(std::move(data)),
      hud_(track, data_ ? data_->revLights : std::array<double, 2>{}), view_{0.65, 0.2, 8.0} {
    drawnGround_.emplace(track);
    park();
    const auto hooks = [this](bool cars) {
        return BrowserModel::Hooks{
            .toggleFavorite = [this](LibraryKind kind,
                                     const std::vector<std::string>& ids) { toggleFavorite(kind, ids); },
            .choose =
                [this, cars](const std::string& id) {
                    if (cars)
                        chooseCar(QString::fromStdString(id));
                    else
                        chooseCircuit(QString::fromStdString(id));
                },
            .wear =
                [this](const std::string& wearer, const std::string& skin) {
                    chooseSkin(QString::fromStdString(wearer), QString::fromStdString(skin));
                },
            .download =
                [this](const std::string& package) {
                    return offline_ ? QString("The content server isn't asked here")
                                    : downloads_.download(QString::fromStdString(package));
                },
            .cancel =
                [this](const std::string& package) { downloads_.cancel(QString::fromStdString(package)); },
            .opened = [this] { askServer(); }};
    };
    carBrowser_ = std::make_unique<BrowserModel>(BrowserModel::Kind::Cars, hooks(true));
    circuitBrowser_ = std::make_unique<BrowserModel>(BrowserModel::Kind::Circuits, hooks(false));
    QObject::connect(carBrowser_.get(), &BrowserModel::tookPick, this, &SceneControls::carChangedTo);
    mods_.setDownloads(&downloads_);
    careers_.setDownloads(&downloads_, [this] { askServer(); });
    downloadsShown_.setSingleShot(true);
    downloadsShown_.setInterval(200);
    connect(&downloadsShown_, &QTimer::timeout, this, [this] {
        carBrowser_->downloadsChanged();
        circuitBrowser_->downloadsChanged();
    });
    connect(&downloads_, &ContentDownloads::progressed, this, [this] {
        if (!downloadsShown_.isActive())
            downloadsShown_.start();
    });
    connect(&downloads_, &ContentDownloads::catalogueChanged, this, [this] {
        browsing_.reset();
        refreshBrowsers();
        refreshCareers();
    });
    // The panel shows both
    connect(this, &SceneControls::settingsChanged, this, &SceneControls::seatPanelChanged);
    connect(this, &SceneControls::contentChanged, this, &SceneControls::viewsChanged);
    connect(&replayModel_, &ReplayModel::carChanged, this, &SceneControls::viewsChanged);
    connect(&mods_, &ModsModel::done, this, &SceneControls::done);
    connect(&careers_, &CareerModel::failed, this, [this](const QString& why) {
        problem_ = why;
        emit problemChanged();
    });
    connect(&careers_, &CareerModel::outAsked, this,
            [this](const QString& inCar, const QString& on, bool race) {
                lentCar_.clear();
                lentTrack_.clear();
                if (inCar.toStdString() != carId_ || on.toStdString() != trackId_)
                    emit loadAsked(inCar, on);
                if (race)
                    startRace();
                else
                    drive();
            });
    connect(&careers_, &CareerModel::raceAsked, this,
            [this](const std::string& id) { askCareer(id, CareerDrive::Mode::Race); });
    connect(&careers_, &CareerModel::testAsked, this,
            [this](const std::string& id) { askCareer(id, CareerDrive::Mode::Test); });
    connect(&mods_, &ModsModel::switchedOff, this, [this](const std::vector<std::string>& ids) {
        settings_.modsOff = ids;
        saveSettings();
    });
    connect(&mods_, &ModsModel::folderChosen, this, [this](const std::optional<std::string>& folder) {
        settings_.modFolder = folder;
        saveSettings();
    });
    connect(&music_, &Soundtrack::switchedOff, this, [this](const std::vector<std::string>& ids) {
        settings_.audio.musicOff = ids;
        saveSettings();
    });
    connect(&music_, &Soundtrack::failed, this, [this](const QString& why) {
        problem_ = why;
        emit problemChanged();
    });
    // Seen at once in a replay that stands, where the camera doesn't move over
    connect(this, &SceneControls::seatChanged, this, [this] {
        if (rerun_)
            camera_.reset();
    });
    connect(&replayModel_, &ReplayModel::cut, this, &SceneControls::cutReplay);
    connect(&clip_, &ClipModel::cut, this, &SceneControls::cutReplay);
    connect(&replayModel_, &ReplayModel::jumped, this, [this] {
        if (sound_)
            sound_->resync();
    });
    connect(&hudEditor_, &HudEditorModel::kept, this, [this](const HudParts& parts) {
        PlayerSettings settings = settings_;
        settings.hudParts = parts;
        changeSettings(settings);
    });
    connect(this, &SceneControls::settingsChanged, this, &SceneControls::menuItemsChanged);
    connect(this, &SceneControls::settingsChanged, this, &SceneControls::carForceChanged);
    connect(this, &SceneControls::contentChanged, this, &SceneControls::carForceChanged);
    connect(this, &SceneControls::liveChanged, this, &SceneControls::menuItemsChanged);
    connect(this, &SceneControls::seatChanged, this, &SceneControls::seatPanelChanged);
    room_ = std::make_unique<RoomModel>(
        RoomModel::Hooks{.enter =
                             [this](const OnlineSession::Wish& wish) {
                                 if (racing() || careerDrive_)
                                     toTitle();
                                 enterRoom(wish);
                             },
                         .leave = [this] { leaveRoom(); },
                         .session = [this] { return online_.get(); },
                         .settings = [this]() -> const PlayerSettings& { return settings_; },
                         .change = [this](const PlayerSettings& next) { changeSettings(next); },
                         .content = [this] { return game_.get(); },
                         .car = [this] { return carId_; },
                         .track = [this] { return trackId_; },
                         .chooseCar = [this](const QString& id) { return chooseCar(id); },
                         .chooseTrack = [this](const QString& id) { return chooseCircuit(id); },
                         .newDay = [this] { startDay(); }});
    connect(room_.get(), &RoomModel::statusChanged, this, &SceneControls::menuItemsChanged);
    connect(room_.get(), &RoomModel::done, this, &SceneControls::done);
    connect(room_.get(), &RoomModel::failed, this, [this](const QString& why) {
        problem_ = why;
        emit problemChanged();
    });
    bindings_ = std::make_unique<ControlBindings>(
        ControlBindings::Hooks{.settings = [this]() -> const PlayerSettings& { return settings_; },
                               .change = [this](const PlayerSettings& next) { changeSettings(next); }});
    connect(this, &SceneControls::settingsChanged, bindings_.get(), &ControlBindings::follow);
    mfd_ = std::make_unique<MfdModel>(
        MfdModel::Hooks{.turn = [this](const GarageTuner& dials) { setDials(dials); },
                        .order =
                            [this](const PitOrders& orders) {
                                if (live_)
                                    live_->askCrew([orders](PitCrew& crew) { crew.stops().order(orders); });
                            },
                        .settings = [this]() -> const PlayerSettings& { return settings_; },
                        .change = [this](const PlayerSettings& next) { changeSettings(next); }});
    connect(this, &SceneControls::settingsChanged, mfd_.get(), &MfdModel::follow);
    garage_ = std::make_unique<GarageModel>(GarageModel::Hooks{
        .chassis = [this](const ChassisSetup& chassis) {
            setup_.chassis = chassis;
            if (live_)
                live_->ask([chassis](DrivenCar& driven) { driven.setChassis(chassis); });
            keepSetup([&](GarageFile& file) { file.keep(data_->garageKey, chassis); });
        },
        .tyres = [this](const TyreSetup& tyres) {
            setup_.tyres = tyres;
            tyresSet_ = true;
            if (live_)
                live_->ask([tyres](DrivenCar& driven) { driven.setTyres(tyres); });
            keepSetup([&](GarageFile& file) { file.keep(data_->garageKey, tyres); });
        },
        .compound = [this](CompoundSlot compound) {
            compound_ = compound;
            // The pressures are the sheet's: the player's own as they set them, or else a new car's on the compound.
            // (The web's car moves them with the compound, and its sheet doesn't tell.)
            const TyreSetup own = ownTyreSetup(*data_, compound);
            if (!tyresSet_)
                setup_.tyres = own;
            if (live_)
                live_->ask([compound, tyres = setup_.tyres](DrivenCar& driven) {
                    driven.fitCompound(compound);
                    driven.setTyres(tyres);
                });
            garage_->setOwnTyres(own, !tyresSet_);
        },
        .aeroPackage = [this](AeroPackage package) {
            aeroPackage_ = package;
            if (live_)
                live_->ask([package](DrivenCar& driven) { driven.setAeroPackage(package); });
        },
        .dials = [this](const GarageTuner& dials) { setDials(dials); },
        .keepPresets = [this](const std::vector<GaragePreset>& presets) {
            return keepSetup([&](GarageFile& file) { file.keep(data_->garageKey, presets); });
        }}, garageFolders());
    loadSetup();
    QObject::connect(this, &SceneControls::settingsChanged, this, &SceneControls::showWornLivery);
    for (const auto signal : {&SceneControls::contentChanged, &SceneControls::settingsChanged,
                              &SceneControls::loadingChanged, &SceneControls::speedUnitChanged})
        QObject::connect(this, signal, this, &SceneControls::refreshBrowsers);
}

SceneControls::~SceneControls() {
    // Nobody hears a signal any more
    blockSignals(true);
    live_.reset();
    followStint();
}

GarageModel::Folders SceneControls::garageFolders() {
    // An exported setup goes where a browser's download would; Load .json looks there and in the usual places
    const auto place = [](QStandardPaths::StandardLocation where) {
        return std::filesystem::path(QStandardPaths::writableLocation(where).toStdString());
    };
    GarageModel::Folders out{.exports = place(QStandardPaths::DownloadLocation), .imports = {}};
    for (const auto where : {QStandardPaths::DownloadLocation, QStandardPaths::DocumentsLocation,
                             QStandardPaths::DesktopLocation}) {
        const std::filesystem::path folder = place(where);
        if (!folder.empty() && std::ranges::find(out.imports, folder) == out.imports.end())
            out.imports.push_back(folder);
    }
    return out;
}

void SceneControls::setGameContent(std::shared_ptr<const GameContent> content) {
    game_ = std::move(content);
    browsing_.reset();
    startDay();
    refreshBrowsers();
    refreshCareers();
}

std::string SceneControls::refreshCareers() {
    if (!game_)
        return {};
    career::Installed here(*game_);
    std::string wrong;
    if (!careerStandIns_.empty())
        wrong = here.standIn(careerStandIns_, *game_);
    careers_.setPages(here, game_.get(), settings_.driverCode,
                      downloads_.allowed() && !offline_ ? downloads_.catalogue() : nullptr);
    return wrong;
}

std::string SceneControls::standInCareers(std::string text) {
    careerStandIns_ = std::move(text);
    return refreshCareers();
}

void SceneControls::setDownloadsFolder(const std::filesystem::path& folder) {
    downloads_.setFolder(folder);
    browsing_.reset();
    refreshBrowsers();
    refreshCareers();
}

void SceneControls::askServer() {
    constexpr std::chrono::minutes kAgain{10};
    const auto now = std::chrono::steady_clock::now();
    if (offline_ || !downloads_.allowed() || (askedServer_ && now - *askedServer_ < kAgain))
        return;
    askedServer_ = now;
    downloads_.refresh();
}

void SceneControls::refreshBrowsers() {
    const Catalogue* offered = downloads_.allowed() ? downloads_.catalogue() : nullptr;
    if (!browsing_ && game_)
        browsing_ = offered ? std::make_shared<const GameContent>(withOffers(*game_, *offered)) : game_;
    const BrowserModel::World world{.content = browsing_,
                                    .library = settings_.library,
                                    .car = carId_,
                                    .track = trackId_,
                                    .loadingTrack = loading_ ? loadingTrack_ : std::string(),
                                    .loading = loading_,
                                    .speedUnit = settings_.speedUnit,
                                    .carSkins = settings_.carSkins,
                                    .bests = bests_,
                                    .driven = lapOwner(),
                                    .downloads = &downloads_};
    carBrowser_->setWorld(world);
    circuitBrowser_->setWorld(world);
}

void SceneControls::toggleFavorite(LibraryKind kind, const std::vector<std::string>& ids) {
    settings_.library = toggledFavorite(settings_.library, kind, ids);
    saveSettings();
}

void SceneControls::park() {
    // Standing on the ground a drive would start on: on a circuit's model the road lies up to a hand's width
    // off the line through its samples, and the car hung over it
    if (data_) {
        const DrivenCar car(*data_, *track_, ground_);
        parked_ = stateOf(car).pose;
        parkedShape_ = shapeOf(*data_);
        return;
    }
    // Without its data it can't be driven: level, at the first place on the grid or the start line
    parkedShape_ = {};
    const TrackSample start = track_->sampleAt(0.0);
    const bool line = track_->data().grid.empty();
    Vector3 place = line ? start.position : track_->data().grid[0].position;
    GroundHit hit;
    if (ground_ != nullptr && ground_->at({place.x, place.z}, place.y + 1.0, hit))
        place.y = hit.height;
    parked_ = rig_->atRest(place, line ? headingOf(start.tangent) : track_->data().grid[0].yaw);
}

void SceneControls::setContent(Content content) {
    // Nothing may hold on to the last car or circuit
    setLive(false);
    setDriving(false);
    setFlying(false);
    track_ = content.track;
    ground_ = content.ground;
    walls_ = content.walls;
    startLamps_ = content.startLamps;
    flagPanels_ = content.flagPanels;
    if (content.stations != nullptr)
        camera_.setStations(*content.stations);
    postFlags_ = {};
    if (flagPanels_ != nullptr) {
        std::vector<double> posts;
        for (const FlagPost& post : flagPanels_->posts())
            posts.push_back(post.s);
        postFlags_ = PostFlags(std::move(posts));
        postFlags_.showAlways(shownFlag_);
    }
    rig_ = content.car;
    driver_ = {};
    lamps_ = {};
    dash_ = content.dash;
    dashMemory_ = {};
    wheels_ = content.wheels != nullptr ? *content.wheels : CarWheels();
    standIn_ = content.standIn;
    mirrors_ = content.mirrors;
    glass_ = content.glass;
    wipers_ = content.wipers;
    extras_ = content.extras;
    extrasMoved_ = {};
    dents_ = content.dents;
    dented_ = {};
    extraSwitches_ = {};
    if (extras_ != nullptr)
        extraSwitches_ = {extras_->switches().there, extras_->switches().opens, extras_->switches().on};
    headlamps_ = content.headlamps;
    seenMirrors_ = {};
    particles_.clear();
    spray_.clear();
    fumes_ = rig_->fumes();
    fumes_.force(flames_);
    const CarEye* eye = rig_->eye(Seat::Cockpit);
    carClass_ = content.carClass;
    hud_.gameModel().setCarClass(carClass_);
    cabin_ = cabinRoom(content.carClass, eye != nullptr ? std::optional(eye->position) : std::nullopt);
    std::optional<WindscreenWater::Glass> glass;
    if (content.glass != nullptr && content.glass->windscreen) {
        const Windscreen& w = *content.glass->windscreen;
        const bool own = wipers_ != nullptr && !wipers_->blades().empty();
        // The car's left is +x
        glass = {w.width(), w.height(), w.across, w.up,
                 own ? wipers_->blades()
                     : usualWipers(content.carClass, eye != nullptr && eye->position.x > 0.05)};
    }
    glassWater_.setGlass(std::move(glass));
    standInDrives_ = {};
    wheelSpin_ = {};
    seating_ = TyreSeating(rig_->seatedWheels(wheels_.tyres()));
    drawnGround_.emplace(*track_);
    show_.setCircuit(*track_, groundShown());
    const ContentTrack* listed = game_ ? game_->track(trackId_) : nullptr;
    const auto words = [](const std::string& of) { return QString::fromStdString(of); };
    preRace_.setCircuit(
        listed != nullptr
            ? ShowModel::Place{track_, words(listed->name), words(listed->layout), words(listed->city),
                               words(listed->country)}
            : ShowModel::Place{track_, words(track_->data().name), {}, words(track_->data().city), {}});
    screens_.clear();
    others_.setContent(std::move(content.others), content.otherCars, *track_, content.othersApart);
    ghost_.setBody(content.ghost);
    ghost_.clear();
    ghostChosen_ = false;
    ghostChoice_.clear();
    emit ghostChanged();
    lastLap_.reset();
    setCarSound(std::move(content.sound), content.soundSource);
    data_ = std::move(content.data);
    recordingFile_ = std::move(content.recording);
    recording_.reset();
    lineGuide_.clear();
    if (data_)
        lineGuide_.setContent(*data_, *track_, ground_);
    problem_.clear();
    emit problemChanged();
    hud_.setContent(*track_, data_ ? data_->revLights : std::array<double, 2>{});
    hud_.setOneTyre(data_ && !data_->garage.onlyTyre.empty());
    loadSetup();
    park();
    titleCamera_.reset();
    seatAsKept();
    if (content.carId != carId_ || content.trackId != trackId_)
        sessionLaps_.clear();
    carId_ = std::move(content.carId);
    trackId_ = std::move(content.trackId);
    shown_ = std::move(content.shown);
    showWornLivery();
    joinRoad();
    startDay();
    if (carId_ == ownCar_ && !careerAsked_) {
        ownCar_.clear();
        lentCar_.clear();
    }
    // Kept as the web keeps them: the choice, and the recents (the web's `pushLibraryRecent` on each change)
    if (settingsFile_) {
        PlayerSettings next = settings_;
        if (!carId_.empty() && carId_ != lentCar_) {
            next.car = carId_;
            next.library = withRecent(next.library, LibraryKind::Cars, carId_);
        }
        if (!trackId_.empty() && trackId_ != lentTrack_) {
            next.track = trackId_;
            next.library = withRecent(next.library, LibraryKind::Circuits, trackId_);
        }
        if (next != settings_) {
            settings_ = next;
            saveSettings();
            emit settingsChanged();
        }
    }
    emit contentChanged();
}

void SceneControls::showWornLivery() {
    const ContentCar* listed = game_ ? game_->car(carId_) : nullptr;
    if (listed == nullptr)
        return;
    QVariantMap car = shown_.value("car").toMap();
    showLivery(car, *listed, settings_.carSkins);
    if (car == shown_.value("car").toMap())
        return;
    shown_["car"] = car;
    emit contentChanged();
}

bool SceneControls::chooseSkin(const QString& carId, const QString& skin) {
    const ContentCar* car = game_ ? game_->car(carId.toStdString()) : nullptr;
    const std::string id = skin.toStdString();
    if (car == nullptr || std::ranges::none_of(car->skins, [&](const ManifestSkin& s) { return skinId(*car, s) == id; }))
        return false;
    const auto kept = settings_.carSkins.find(car->id);
    if (kept != settings_.carSkins.end() && kept->second == id)
        return false;
    settings_.carSkins[car->id] = id;
    saveSettings();
    return true;
}

bool SceneControls::chooseCar(const QString& id) {
    const ContentCar* car = game_ ? game_->car(id.toStdString()) : nullptr;
    if (car == nullptr || car->notDrivable)
        return false;
    // Chosen by the player now, whoever had it loaded
    lentCar_.clear();
    ownCar_.clear();
    emit loadAsked(id, {});
    return true;
}

bool SceneControls::chooseCircuit(const QString& id) {
    if (game_ == nullptr || game_->track(id.toStdString()) == nullptr)
        return false;
    loadingTrack_ = id.toStdString();
    lentTrack_.clear();
    emit loadAsked({}, id);
    return true;
}

void SceneControls::nextCar() {
    if (game_ == nullptr || game_->cars.empty())
        return;
    const auto& cars = game_->cars;
    const auto at = std::ranges::find(cars, carId_, &ContentCar::id);
    std::size_t i = at == cars.end() ? cars.size() - 1 : static_cast<std::size_t>(at - cars.begin());
    for (std::size_t tried = 0; tried < cars.size(); tried++) {
        i = (i + 1) % cars.size();
        if (cars[i].id != carId_ && chooseCar(QString::fromStdString(cars[i].id)))
            return;
    }
}

void SceneControls::nextCircuit() {
    if (game_ == nullptr || game_->tracks.empty())
        return;
    const auto& tracks = game_->tracks;
    const auto at = std::ranges::find(tracks, trackId_, &ContentTrack::id);
    const std::size_t i = at == tracks.end() ? 0 : static_cast<std::size_t>(at - tracks.begin() + 1) % tracks.size();
    if (tracks[i].id != trackId_)
        chooseCircuit(QString::fromStdString(tracks[i].id));
}

void SceneControls::setLoading(bool loading, const QString& problem) {
    if (loading == loading_ && problem == loadProblem_)
        return;
    loading_ = loading;
    loadProblem_ = problem;
    emit loadingChanged();
}

SceneControls::Subject SceneControls::roadAt(double metres) const {
    const TrackSample road = track_->sampleAt(metres);
    return {single(road.position), headingOf(road.tangent)};
}

void SceneControls::setSpinning(bool spinning) {
    if (spinning == spinning_)
        return;
    spinning_ = spinning;
    emit spinningChanged();
}

void SceneControls::setFlying(bool flying) {
    if (flying == flying_)
        return;
    if (flying) {
        setDriving(false);
        setAutopilot(false);
        setTitle(false);
    }
    flying_ = flying;
    if (flying) {
        before_ = view_;
        flown_ = 0.0;
        setSpinning(false);
        // From behind and above
        view_ = {std::numbers::pi, 0.25, 30.0};
    } else {
        view_ = before_;
    }
    emit flyingChanged();
}

bool SceneControls::loadRecording() {
    if (recording_)
        return true;
    try {
        recording_.emplace(recordingFile_);
        problem_.clear();
    } catch (const std::exception& e) {
        problem_ = QString::fromUtf8(e.what());
    }
    emit problemChanged();
    return recording_.has_value();
}

void SceneControls::setDriving(bool driving) {
    if (driving == driving_ || (driving && !loadRecording()))
        return;
    if (driving) {
        setFlying(false);
        setLive(false);
        setTitle(false);
    }
    driving_ = driving;
    driven_ = 0.0;
    watch(driving);
    emit drivingChanged();
}

void SceneControls::watch(bool driven) {
    if (driven) {
        before_ = view_;
        setSpinning(false);
        wheelSpin_ = {};
        grime_ = {};
        camera_.reset();
        // Reading a recording, or setting up the car, took a moment
        since_ = Clock::now();
        steered_ = since_;
        // From behind and above
        view_ = {std::numbers::pi, 0.2, 8.0};
    } else {
        view_ = before_;
    }
}

void SceneControls::setCarSound(std::shared_ptr<const CarSoundFiles> files, CarSoundSource source) {
    soundFiles_ = std::move(files);
    soundSource_ = source;
}

void SceneControls::gatherSounds() {
    sounds_.clear();
    if (soundFiles_) {
        sounds_.push_back({soundFiles_, soundSource_});
        for (std::size_t i = 0; i < others_.count(); i++) {
            const LoadedCar& car = others_.seated(i).car;
            if (soundOfOther(i) == 0 && car.sound && car.sound != soundFiles_)
                sounds_.push_back({car.sound, car.soundSource});
        }
    }
    clip_.useSound(sounds_);
}

std::size_t SceneControls::soundOfOther(std::size_t other) const {
    const auto found = std::ranges::find(sounds_, others_.seated(other).car.sound, &ModelSound::files);
    return found == sounds_.end() ? 0 : static_cast<std::size_t>(found - sounds_.begin());
}

void SceneControls::startSound(std::size_t as) {
    if (sound_)
        soundGaps_ += sound_->gaps();
    sound_.reset();
    heardAs_ = as;
    if (sounds_.empty())
        return;
    try {
        sound_ = std::make_unique<CarSoundPlayer>(sounds_, as, std::random_device{}());
        soundPlayed_ = true;
    } catch (const std::exception& e) {
        problem_ = QString::fromUtf8(e.what());
        emit problemChanged();
    }
}

namespace {

/// What the car's sound hears of the live car, as the web's telemetry gives it
CarSoundInputs soundOf(const DriveState& car, bool inside, bool paused, const AudioSettings& audio) {
    CarSoundInputs in;
    in.kerbVolume = audio.kerbs;
    in.muted = audio.muted;
    in.volume = audio.volume;
    in.speedKmh = js::max(0.0, car.place.forwards * 3.6);
    in.rpm = js::round(car.engineRpm);
    in.throttle = car.throttle;
    in.brake = car.brake;
    in.gear = car.gear;
    // The web's tcCutFraction, to three places
    in.tcCut = js::round(js::max(0.0, 1.0 - car.traction) * 1000.0) / 1000.0;
    // As the web's cars tell it: cutting by a fiftieth or more
    in.tcActive = car.traction < 0.98;
    in.shaftSpeed = car.shaftSpeed;
    in.shaftTorque = car.shaftTorque;
    in.stalled = car.stalled;
    if (car.motor) {
        in.motorPower = car.motor->power;
        in.motorRpm = car.motor->rpm;
        // The banks then mute the engine alone
        in.stalled = in.stalled || car.motor->alone;
    }
    in.boostBar = js::round(car.boostBar * 100.0) / 100.0;
    bool kerb = false;
    for (std::size_t i = 0; i < kWheels; i++) {
        in.slipRatios[i] = car.slips[i].ratio;
        in.slipAnglesDeg[i] = car.slips[i].angle * (180.0 / std::numbers::pi);
        in.loadsN[i] = car.slips[i].load;
        in.combinedSlips[i] = car.slips[i].combined;
        in.suspensionMs[i] = car.travelSpeeds[i];
        in.brakeTempsC[i] = car.tyres[i].brake;
        in.tyreDirt[i] = car.tyres[i].dirt;
        const Surface on = car.surfaces[i];
        in.wheelSurfaces[i] = on == Surface::Kerb || on == Surface::Sausage ? CarSoundInputs::Surface::Kerb
                              : on == Surface::Grass                        ? CarSoundInputs::Surface::Grass
                              : on == Surface::Runoff || on == Surface::Gravel
                                  ? CarSoundInputs::Surface::Runoff
                                  : CarSoundInputs::Surface::Asphalt;
        kerb = kerb || in.wheelSurfaces[i] == CarSoundInputs::Surface::Kerb;
    }
    const auto front = [&](auto... kinds) {
        return ((car.surfaces[0] == kinds || car.surfaces[1] == kinds) || ...);
    };
    in.surface = kerb                                       ? CarSoundInputs::Surface::Kerb
                 : front(Surface::Grass)                    ? CarSoundInputs::Surface::Grass
                 : front(Surface::Runoff, Surface::Gravel) ? CarSoundInputs::Surface::Runoff
                                                            : CarSoundInputs::Surface::Asphalt;
    in.brakeBiasPct = car.brakeBias;
    in.along = car.place.s;
    in.inside = inside;
    in.paused = paused;
    return in;
}

} // namespace

void SceneControls::setLive(bool live) {
    if (live == this->live() || (live && !data_))
        return;
    if (live) {
        setFlying(false);
        setDriving(false);
        setTitle(false);
        // In a room all the others are people
        Traffic::Wish others = online_ ? Traffic::Wish() : others_.wish();
        if (careerDrive_)
            others.drivers = careerDrive_->drivers();
        boostLatched_ = false;
        live_ = std::make_unique<DriveThread>(*data_, *track_, 1.0, ground_, walls_, others);
        // Cold tyres are as warm as the air
        startDay();
        live_->ask([](DrivenCar& car) { car.toGrid(); });
        // A new session: the last one's best lap is no reference
        const LapOwnerKey lapsOf = lapOwner();
        hud_.forgetBest({.trackId = lapsOf.trackId,
                         .vehicle = lapsOf.vehicle,
                         .modCar = lapsOf.modCar,
                         .driverName = settings_.driverName,
                         .driverCode = settings_.driverCode,
                         .geometry = trackGeometryKey(*track_)});
        lapClass_.clear();
        live_->ask([drives = autopilot_](DrivenCar& car) { car.autopilotDrives = drives; });
        controls_.reset();
        extraSwitches_.shut();
        // Start on the title screen, say
        holdButtons();
        // The player's rim turns as far as the car's steering wheel
        controls_.wheelLock = data_->wheelLock;
        applySettings();
        putSetupOn();
        live_->askCrew([](PitCrew& crew) { crew.newRun(); });
        if (qualifying_)
            live_->startQualifying(qualifyingWanted() * 60.0, race_->seed, race_->setup);
        else if (race_)
            live_->startRace(race_->seed, race_->setup, race_->qualified);
        else
            startOthers();
        stopsSeen_ = 0;
        restartHeld_ = false;
        gatherSounds();
        startSound(0);
    } else {
        leaveCareer();
        roomStart_.reset();
        if (online_)
            online_->desk().leave();
        if (sound_)
            soundGaps_ += sound_->gaps();
        sound_.reset();
        dropReplay();
        leaveCamera();
        live_.reset();
        // Practice is alone on the circuit
        if (race_) {
            race_.reset();
            qualifying_ = false;
            others_.setContent({}, 0, *track_);
        }
        stopFeeling();
        autopilot_ = false;
        livePaused_ = false;
        emit pausedChanged();
        emit replayingChanged();
        seatPanel_ = false;
        emit seatPanelChanged();
        instruments_.clear();
        emit instrumentsChanged();
    }
    raceKept_.reset();
    followStint();
    instrumentsAt_ = 0;
    watch(live);
    emit liveChanged();
    emit autopilotChanged();
}

void SceneControls::setForceFeedback(bool on) {
    turnForceFeedback(on);
    if (settings_.wheel.ffbEnabled == on)
        return;
    settings_.wheel.ffbEnabled = on;
    saveSettings();
}

void SceneControls::turnForceFeedback(bool on) {
    if (on == forceFeedback_)
        return;
    forceFeedback_ = on;
    if (!on)
        stopFeeling();
    emit forceFeedbackChanged();
}

void SceneControls::setPaused(bool paused) {
    if (!live_ || paused == livePaused_)
        return;
    if (paused) {
        closeSeatPanel();
        // As long as the menu is open
        menuReplays_ = rerun_ || canReplay();
        emit menuItemsChanged();
    }
    livePaused_ = paused;
    // Under an open replay it still waits
    live_->setPaused(waiting());
    followStint();
    // The button that chose Resume or Grid start is still down
    if (!paused)
        holdButtons();
    // The menu opens on Resume
    if (paused)
        setMenuChoice(0);
    emit pausedChanged();
}

void SceneControls::restart() {
    if (watching_)
        return;
    // A round's qualifying goes on with another flying lap. Its race costs a mulligan, and none is lost to a
    // key pressed by chance
    if (careerDrive_ && racing() && !livePaused_) {
        if (careerDrive_->canRestart()) {
            setPaused(true);
            emit restartAsked();
        }
        return;
    }
    // Everybody's race isn't lost to one, either
    if (roomRacing() && !livePaused_) {
        if (canRestart()) {
            setPaused(true);
            emit restartAsked();
        }
        return;
    }
    startRun((careerDrive_ && qualifying()) || roomQualifies_);
}

bool SceneControls::canRestart() const {
    if (roomRacing())
        return online_->room().isHost();
    return !careerDrive_ || careerDrive_->canRestart();
}

void SceneControls::startOthers() {
    if (others_.about() && !online_)
        live_->startOthers(std::random_device{}(), damageLevelNamed(settings_.practiceDamage));
}

void SceneControls::raceBegins(const RaceState& race) {
    qualifying_ = false;
    race_->qualified = race.qualified;
    // resetRun: as `startRun`, but the drive has started it already
    runId_++;
    show_.restart();
    autopilot_ = false;
    restartHeld_ = false;
    controls_.reset();
    extraSwitches_.shut();
    grime_ = {};
    camera_.reset();
    emit autopilotChanged();
    leaveCamera();
    // The menu is a race's now
    emit liveChanged();
}

std::size_t SceneControls::othersMoving() const {
    if (!live_)
        return 0;
    const auto others = live_->others();
    return static_cast<std::size_t>(std::ranges::count_if(
        others, [](const auto& car) { return car && car->state->place.forwards > 1.0; }));
}

void SceneControls::newRun() {
    closeSeatPanel();
    closeReplay();
    leaveCamera();
    runId_++;
    show_.restart();
    restartHeld_ = false;
    controls_.reset();
    extraSwitches_.shut();
    grime_ = {};
    camera_.reset();
}

void SceneControls::startRun(bool flying) {
    if (!live_ || (careerDrive_ && racing() && !careerDrive_->restart()))
        return;
    if (roomRacing()) {
        if (canRestart())
            online_->restartRace();
        setPaused(false);
        return;
    }
    // resetRun: a new run, without the autopilot, the keys' pedals let go; then the grid, as practice's grid
    // start, or a flying lap
    newRun();
    // Whoever restarts under the show wants to drive
    preRace_.start();
    leavePreRace();
    autopilot_ = false;
    // The grid of qualifying stays for its race's next starts, unless there is to be none
    if (race_ && qualifyingWanted() == 0.0)
        race_->qualified.reset();
    live_->askCrew([flying, toGrid = racing()](PitCrew& crew) {
        crew.car().autopilotDrives = false;
        // Repaired before it is put down
        crew.newRun();
        if (toGrid)
            crew.car().toGrid();
        else if (flying)
            crew.car().toFlyingStart();
        else
            crew.car().toGrid();
    });
    if (racing())
        live_->startRace(race_->seed, race_->setup, race_->qualified);
    else if (!qualifying_)
        startOthers();
    emit autopilotChanged();
    // restartAndResume
    setPaused(false);
}

namespace {

/// The panel's rows, top to bottom; `View` changes between the two views that have a seat
enum class SeatRow { View, Up, Forwards, Tilt, Wider, Right };
constexpr int kSeatRows = 6;

/// One step of a row, or nothing for the view's
SeatShift seatStep(SeatRow row, double steps) {
    switch (row) {
    case SeatRow::View:
        break;
    case SeatRow::Up:
        return {.up = steps * kSeatStep};
    case SeatRow::Forwards:
        return {.forwards = steps * kSeatStep};
    case SeatRow::Tilt:
        return {.tilt = steps * kSeatTiltStep};
    case SeatRow::Wider:
        return {.wider = steps * kSeatWiderStep};
    case SeatRow::Right:
        return {.right = steps * kSeatStep};
    }
    return {};
}

/// What a key pressed with Alt does to the seat (the web's `nudgeStepForKey`): a step, the car's own seat
/// again, or no such key
struct SeatKey {
    bool known = true;
    std::optional<SeatShift> step;
};

SeatKey seatKey(int key) {
    switch (key) {
    case Qt::Key_Up:
        return {.step = seatStep(SeatRow::Forwards, 1.0)};
    case Qt::Key_Down:
        return {.step = seatStep(SeatRow::Forwards, -1.0)};
    case Qt::Key_Right:
        return {.step = seatStep(SeatRow::Right, 1.0)};
    case Qt::Key_Left:
        return {.step = seatStep(SeatRow::Right, -1.0)};
    case Qt::Key_Equal:
    case Qt::Key_Plus:
    case Qt::Key_PageUp:
        return {.step = seatStep(SeatRow::Up, 1.0)};
    case Qt::Key_Minus:
    case Qt::Key_PageDown:
        return {.step = seatStep(SeatRow::Up, -1.0)};
    case Qt::Key_BracketRight:
        return {.step = seatStep(SeatRow::Tilt, 1.0)};
    case Qt::Key_BracketLeft:
        return {.step = seatStep(SeatRow::Tilt, -1.0)};
    case Qt::Key_0:
        return {.step = std::nullopt};
    default:
        return {.known = false, .step = std::nullopt};
    }
}

} // namespace

std::optional<CarEye> SceneControls::eyeOf(Seat seat) const {
    const CarEye* own = watchedRig().eye(seat);
    if (own == nullptr)
        return std::nullopt;
    // Where the player sits is for their own car
    const auto theirs = followedOther() ? settings_.seats.end() : settings_.seats.find(carId_);
    const double wider =
        settings_.cockpitFieldOfView ? *settings_.cockpitFieldOfView - carFieldOfView() : 0.0;
    return seatedEye(*own, seat, theirs == settings_.seats.end() ? CarSeat{} : theirs->second, wider);
}

double SceneControls::carFieldOfView() const {
    const CarEye* cockpit = rig_->eye(Seat::Cockpit);
    return cockpit != nullptr ? cockpit->fieldOfViewDeg : 60.0;
}

void SceneControls::openSeatPanel() {
    if (!live_ || seatPanel_ || rerun_)
        return;
    // The seat moves the views from the driver's seat: from any other it starts in the cockpit
    CarSeat any;
    if (shiftOf(any, seat_) == nullptr)
        setSeatName(QStringLiteral("cockpit"));
    if (shiftOf(any, seat_) == nullptr)
        return;
    seatPanel_ = true;
    seatRow_ = 0;
    // A button held as it opens counts once let go and pressed again
    seatRepeats_ = Clock::time_point::max();
    cameraKeyDown_.reset();
    cameraButtonDown_.reset();
    live_->setPaused(true);
    if (std::exchange(livePaused_, false))
        emit pausedChanged();
    emit seatPanelChanged();
}

void SceneControls::closeSeatPanel() {
    if (!seatPanel_)
        return;
    seatPanel_ = false;
    live_->setPaused(waiting());
    // The button that closed it is still down
    holdButtons();
    emit seatPanelChanged();
}

const CarRig& SceneControls::watchedRig() const {
    const std::optional<std::size_t> other = followedOther();
    return other ? others_.seated(*other).rig : *rig_;
}

bool SceneControls::sameModel(std::size_t other) const {
    return glass_ != nullptr && &others_.seated(other).car.glass == glass_;
}

const DriveState& SceneControls::watchedCar() {
    if (rerun_)
        return rerun_->followedCar();
    if (const std::optional<std::size_t> other = followedOther())
        return *online_->road()->seats()[*other].car;
    return live_->state();
}

std::optional<std::size_t> SceneControls::followedOther() const {
    if (rerun_)
        return rerun_->followedOther();
    const std::optional<std::size_t> seat = watching_ && online_ ? online_->watched() : std::nullopt;
    return seat && *seat < others_.count() ? seat : std::nullopt;
}

const DriveState& SceneControls::shownCar() {
    return rerun_ ? rerun_->car() : live_->state();
}

bool SceneControls::canReplay() const {
    // From the race's result, but not from the other shows
    return hasReplay() && !watching_ && !preRace_.playing() && !show_.takesScreen() &&
           (!show_.films() || resultShown_);
}

bool SceneControls::openReplay(bool fromStart, bool plays) {
    if (rerun_ || !canReplay())
        return false;
    closeSeatPanel();
    live_->setPaused(true);
    if (std::exchange(livePaused_, false))
        emit pausedChanged();
    rerun_ = std::make_unique<Rerun>(*live_, fromStart, plays, othersNow());
    replayModel_.open(*rerun_, raceDrivers());
    // A mod's by its own name
    clip_.open(*rerun_, trackId_.substr(trackId_.rfind('/') + 1));
    // The free camera flies on in it, but not after it
    seatBefore_ = {backTo_.value_or(seat_), settings_.camera};
    // What opened it is still down
    holdButtons();
    cutReplay();
    followStint();
    emit replayingChanged();
    return true;
}

void SceneControls::closeReplay() {
    if (!rerun_)
        return;
    dropReplay();
    cutReplay();
    live_->setPaused(waiting());
    followStint();
    // What closed it is still down
    holdButtons();
    emit replayingChanged();
}

bool SceneControls::canFlashback() const {
    if (!rerun_)
        return false;
    const DriveState& now = live_->state();
    // A round is raced again for a mulligan, not from a moment of it
    if (careerDrive_ && careerDrive_->races())
        return false;
    return !now.qualifying && !now.ownRace && (!now.race || now.race->phase == RaceState::Phase::Racing);
}

void SceneControls::flashback() {
    if (!canFlashback())
        return;
    // Before it drives on
    live_->flashback(rerun_->player.time());
    // Nothing held for the replay is a pedal now
    controls_.reset();
    if (std::exchange(autopilot_, false))
        emit autopilotChanged();
    closeReplay();
}

void SceneControls::dropReplay() {
    clip_.close();
    rerun_.reset();
    replayModel_.close();
    const std::optional<SeatBefore> before = std::exchange(seatBefore_, std::nullopt);
    if (!before)
        return;
    backTo_.reset();
    // Unless another was chosen in the settings meanwhile
    if (settings_.camera != before->kept) {
        seatAsKept();
    } else if (seat_ != before->seat) {
        seat_ = before->seat;
        emit seatChanged();
    }
}

bool SceneControls::replayKey(const QKeyEvent& press) {
    constexpr double kSeek = 5.0;
    if (!rerun_ || livePaused_ || settingsOpen_ || replayPicks_ ||
        (press.modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)))
        return false;
    const auto found = keyActions_.find(keyCodeOf(press));
    if (found != keyActions_.end() && found->second == KeyAction::Replay)
        return false;
    switch (press.key()) {
    case Qt::Key_Space:
        if (!press.isAutoRepeat())
            replayModel_.toggle();
        return true;
    case Qt::Key_Left:
        replayModel_.seekBy(-kSeek);
        return true;
    case Qt::Key_Right:
        replayModel_.seekBy(kSeek);
        return true;
    case Qt::Key_Comma:
        replayModel_.step(-1);
        return true;
    case Qt::Key_Period:
        replayModel_.step(1);
        return true;
    case Qt::Key_Tab:
        replayModel_.nextCar(press.modifiers().testFlag(Qt::ShiftModifier) ? -1 : 1);
        return true;
    case Qt::Key_Backtab:
        replayModel_.nextCar(-1);
        return true;
    case Qt::Key_F:
        if (!canFlashback() || fliesCamera())
            return false;
        if (!press.isAutoRepeat())
            flashback();
        return true;
    case Qt::Key_N:
        if (replayModel_.highlight() < 0 || fliesCamera())
            return false;
        if (!press.isAutoRepeat())
            replayModel_.skipHighlight();
        return true;
    default:
        return false;
    }
}

void SceneControls::cutReplay() {
    camera_.reset();
    if (sound_)
        sound_->resync();
}

void SceneControls::followReplay(double seconds) {
    if (replayAfter_ && live_ && !waiting()) {
        replayAfter_->first -= seconds;
        if (replayAfter_->first <= 0.0) {
            const double speed = std::exchange(replayAfter_, std::nullopt)->second;
            if (openReplay(speed > 0.0, true))
                rerun_->player.setSpeed(speed);
        }
    }
    if (!rerun_)
        return;
    const ReplayedModel mine{.rig = *rig_,
                             .wheels = wheels_,
                             .middle = live_->shape().middle - rig_->axlesAhead(),
                             .lock = data_->chassis.steeringLock * kPerDegree};
    // It stands under the pause menu
    const bool cut = rerun_->advance(
        livePaused_ ? 0.0 : seconds, mine, [this](std::size_t car) { return others_.model(car); },
        groundShown());
    if (cut)
        cutReplay();
    replayModel_.update();
}

void SceneControls::setSeatRow(int row) {
    row = ((row % kSeatRows) + kSeatRows) % kSeatRows;
    if (row == seatRow_)
        return;
    seatRow_ = row;
    emit seatPanelChanged();
}

QVariantMap SceneControls::seatShift() const {
    const auto theirs = settings_.seats.find(carId_);
    const CarSeat seat = theirs == settings_.seats.end() ? CarSeat{} : theirs->second;
    const SeatShift* found = shiftOf(seat, seat_);
    const SeatShift shift = found != nullptr ? *found : SeatShift{};
    const std::optional<CarEye> eye = eyeOf(seat_);
    return {{"up", shift.up},       {"forwards", shift.forwards},
            {"right", shift.right}, {"tilt", shift.tilt},
            {"wider", shift.wider}, {"fieldOfView", eye ? eye->fieldOfViewDeg : 0.0}};
}

void SceneControls::moveSeat(const std::optional<SeatShift>& step) {
    PlayerSettings next = settings_;
    CarSeat& seat = next.seats[carId_];
    SeatShift* shift = shiftOf(seat, seat_);
    if (shift == nullptr)
        return;
    *shift = step ? shiftedBy(*shift, *step) : SeatShift{};
    if (seat == CarSeat{})
        next.seats.erase(carId_);
    changeSettings(next);
}

void SceneControls::stepSeat(int row, int by) {
    const SeatRow which = static_cast<SeatRow>(row);
    UiCues::instance().cue(QStringLiteral("move"));
    if (which == SeatRow::View)
        setSeatName(seat_ == Seat::Cockpit ? QStringLiteral("dash") : QStringLiteral("cockpit"));
    else
        moveSeat(seatStep(which, by));
}

void SceneControls::resetSeatRow(int row) {
    const auto theirs = settings_.seats.find(carId_);
    const SeatShift* now = theirs == settings_.seats.end() ? nullptr : shiftOf(theirs->second, seat_);
    if (now == nullptr)
        return;
    SeatShift back;
    switch (static_cast<SeatRow>(row)) {
    case SeatRow::View:
        return;
    case SeatRow::Up:
        back.up = -now->up;
        break;
    case SeatRow::Forwards:
        back.forwards = -now->forwards;
        break;
    case SeatRow::Tilt:
        back.tilt = -now->tilt;
        break;
    case SeatRow::Wider:
        back.wider = -now->wider;
        break;
    case SeatRow::Right:
        back.right = -now->right;
        break;
    }
    moveSeat(back);
}

void SceneControls::resetSeats() {
    PlayerSettings next = settings_;
    next.seats.clear();
    changeSettings(next);
}

FfbSettings SceneControls::forceSettings() const {
    return ffbSettings(playerWheel(), data_ ? data_->garageKey : std::string());
}

QVariantMap SceneControls::carForce() const {
    const auto own = settings_.wheel.carForces.find(data_ ? data_->garageKey : std::string());
    if (own == settings_.wheel.carForces.end())
        return {};
    return {{"gain", own->second.gain}, {"minForce", own->second.minForce}};
}

std::optional<ForceReading> SceneControls::forceReading() {
    if (pretendedForce_ || !feel_ || !live_)
        return pretendedForce_;
    // At rest while somebody else drives
    return live_->state().force.value_or(ForceReading{});
}

void SceneControls::takeSuggestedForce() {
    const std::optional<ForceReading> reading = forceReading();
    if (!live_ || !data_ || !reading || !reading->suggested)
        return;
    PlayerSettings next = settings_;
    const auto [own, added] = next.wheel.carForces.try_emplace(data_->garageKey);
    if (added)
        own->second.minForce = playerWheel().ffbMinForce;
    own->second.gain = *reading->suggested;
    changeSettings(next);
    live_->resetForceMeter();
}

void SceneControls::setCarForce(const QString& key, double value) {
    PlayerSettings next = settings_;
    const auto own = next.wheel.carForces.find(data_ ? data_->garageKey : std::string());
    if (own == next.wheel.carForces.end() || !std::isfinite(value))
        return;
    if (key == QLatin1String("gain"))
        own->second.gain = std::clamp(value, 0.0, 2.0);
    else if (key == QLatin1String("minForce"))
        own->second.minForce = std::clamp(value, 0.0, 0.2);
    changeSettings(next);
}

void SceneControls::clearCarForce() {
    PlayerSettings next = settings_;
    if (data_)
        next.wheel.carForces.erase(data_->garageKey);
    changeSettings(next);
}

void SceneControls::clearCarForces() {
    PlayerSettings next = settings_;
    next.wheel.carForces.clear();
    changeSettings(next);
}

bool SceneControls::seatPanelKey(const QKeyEvent& press) {
    if (!seatPanel_)
        return false;
    switch (press.key()) {
    case Qt::Key_Up:
        setSeatRow(seatRow_ - 1);
        break;
    case Qt::Key_Down:
        setSeatRow(seatRow_ + 1);
        break;
    case Qt::Key_Left:
        stepSeat(seatRow_, -1);
        break;
    case Qt::Key_Right:
        stepSeat(seatRow_, 1);
        break;
    case Qt::Key_Return:
    case Qt::Key_Enter:
        resetSeatRow(seatRow_);
        break;
    case Qt::Key_R:
        if (!press.isAutoRepeat())
            resetSeat();
        break;
    case Qt::Key_Escape:
        if (!press.isAutoRepeat())
            closeSeatPanel();
        break;
    default:
        if (const auto found = keyActions_.find(keyCodeOf(press));
            found != keyActions_.end() && found->second == KeyAction::Camera && !press.isAutoRepeat())
            closeSeatPanel();
        break;
    }
    return true;
}

bool SceneControls::seatKeys(const QKeyEvent& press) {
    if (!live_ || waiting())
        return false;
    const int key = press.key();
    if (press.modifiers().testFlag(Qt::AltModifier) && !keys_.altDrives(keyActions_)) {
        // Nothing else sees a key pressed with Alt
        if (const SeatKey does = seatKey(key); does.known)
            moveSeat(does.step);
        return true;
    }
    if ((key != Qt::Key_BracketLeft && key != Qt::Key_BracketRight) || keyActions_.contains(keyCodeOf(press)))
        return false;
    const double step = key == Qt::Key_BracketLeft ? -1.0 : 1.0;
    CarSeat any;
    if (shiftOf(any, seat_) != nullptr) {
        moveSeat(seatStep(SeatRow::Wider, step));
    } else {
        // In the other views, every car's
        PlayerSettings next = settings_;
        next.cockpitFieldOfView = std::round(std::clamp(
            settings_.cockpitFieldOfView.value_or(carFieldOfView()) + step, kNarrowestView, kWidestView));
        changeSettings(next);
    }
    return true;
}

void SceneControls::cameraHeld(bool buttonPressed, bool buttonDown) {
    const Clock::time_point now = Clock::now();
    constexpr auto kHold = std::chrono::milliseconds(450);
    if (waiting() || settingsOpen_) {
        cameraKeyDown_.reset();
        cameraButtonDown_.reset();
        return;
    }
    if (buttonPressed) {
        cameraButtonDown_ = now;
    } else if (cameraButtonDown_ && !buttonDown) {
        cameraButtonDown_.reset();
        changeSeat();
    }
    if ((cameraKeyDown_ && now - *cameraKeyDown_ >= kHold) ||
        (cameraButtonDown_ && now - *cameraButtonDown_ >= kHold))
        openSeatPanel();
}

std::vector<SceneControls::MenuItem> SceneControls::menu() const {
    using enum MenuItem;
    std::vector<MenuItem> out{Resume, GridStart, Garage, Conditions, Telemetry, Settings, MainMenu};
    if (racing())
        out = {Resume, GridStart, RaceSettings, Garage, Conditions, Telemetry, Settings, MainMenu};
    else if (qualifying())
        out = {Resume, GridStart, EndQualifying, Garage, Conditions, Telemetry, Settings, MainMenu};
    if (menuReplays_)
        out.insert(out.end() - 2, Replay);
    // Not out of a race of one's own
    if (OnlineSession::possible() && !careerDrive_ && (online_ || (!racing() && !qualifying())))
        out.insert(out.end() - 2, Multiplayer);
    if (careerDrive_) {
        // On its own terms, and in its own weather
        std::erase(out, RaceSettings);
        std::erase(out, Conditions);
        if (racing() && !careerDrive_->canRestart())
            std::erase(out, GridStart);
    }
    if (roomRacing()) {
        // The host's settings hold
        std::erase(out, RaceSettings);
        std::erase(out, Conditions);
        if (!canRestart())
            std::erase(out, GridStart);
        out.insert(out.end() - 1, LeaveRace);
    } else if (roomQualifies_ && online_->room().isHost()) {
        out.insert(out.begin() + 2, EndQualifying);
    }
    // The room's, chosen on its page
    if (online_ && online_->room().lobby())
        std::erase(out, Conditions);
    // Without a car there is none to set up or put back
    if (watching_)
        std::erase_if(out, [](MenuItem item) { return item == GridStart || item == Garage; });
    return out;
}

QStringList SceneControls::menuItems() const {
    QStringList out;
    for (const MenuItem item : menu())
        switch (item) {
        case MenuItem::Resume:
            out.append(QStringLiteral("Resume"));
            break;
        case MenuItem::GridStart:
            out.append((careerDrive_ && qualifying()) || roomQualifies_ ? QStringLiteral("Flying lap")
                       : !racing()                                      ? QStringLiteral("Grid start")
                       : raceChanges() ? QStringLiteral("Apply & restart race")
                                       : QStringLiteral("Restart race"));
            break;
        case MenuItem::EndQualifying:
            out.append(QStringLiteral("End qualifying"));
            break;
        case MenuItem::RaceSettings:
            out.append(QStringLiteral("Race settings"));
            break;
        case MenuItem::Garage:
            out.append(QStringLiteral("Garage"));
            break;
        case MenuItem::Conditions:
            out.append(QStringLiteral("Conditions"));
            break;
        case MenuItem::Telemetry:
            out.append(QStringLiteral("Lap telemetry"));
            break;
        case MenuItem::Replay:
            out.append(QStringLiteral("Watch replay"));
            break;
        case MenuItem::Multiplayer:
            out.append(QStringLiteral("Multiplayer"));
            break;
        case MenuItem::Settings:
            out.append(QStringLiteral("Settings"));
            break;
        case MenuItem::LeaveRace:
            out.append(QStringLiteral("Leave race"));
            break;
        case MenuItem::MainMenu:
            out.append(careerDrive_ ? QStringLiteral("Back to career") : QStringLiteral("Main menu"));
            break;
        }
    return out;
}

bool SceneControls::raceChanges() const {
    return racing() && race_ && !careerDrive_ && raceWanted() != race_->setup;
}

void SceneControls::restartRace() {
    if (!raceChanges()) {
        startRun(false);
        return;
    }
    RunningRace again = *race_;
    // Another field doesn't line up by the times of this one
    if (qualifyingWanted() == 0.0 || raceWanted().opponents != again.setup.opponents)
        again.qualified.reset();
    // Another field may be on its way: as from the title screen
    toTitle();
    again_ = std::move(again);
    startRace();
}

void SceneControls::setMenuChoice(int choice) {
    const int items = static_cast<int>(menu().size());
    choice = ((choice % items) + items) % items;
    if (choice == menuChoice_)
        return;
    menuChoice_ = choice;
    emit menuChoiceChanged();
}

void SceneControls::stepMenu(int by) {
    UiCues::instance().cue(QStringLiteral("move"));
    setMenuChoice(menuChoice_ + by);
}

void SceneControls::resumeByKey() {
    UiCues::instance().cue(QStringLiteral("back"));
    setPaused(false);
}

void SceneControls::chooseAt(int place) {
    const std::vector<MenuItem> items = menu();
    if (place >= 0 && static_cast<std::size_t>(place) < items.size())
        choose(static_cast<int>(items[static_cast<std::size_t>(place)]));
}

void SceneControls::choose(int item) {
    UiCues::instance().cue(QStringLiteral("confirm"));
    switch (static_cast<MenuItem>(item)) {
    case MenuItem::Resume:
        setPaused(false);
        break;
    case MenuItem::GridStart:
        // A race under way is asked about first
        if (racing())
            emit restartAsked();
        else
            restart();
        break;
    case MenuItem::EndQualifying:
        closeReplay();
        if (roomQualifies_)
            online_->endQualifying();
        else
            live_->endQualifying();
        setPaused(false);
        break;
    case MenuItem::RaceSettings:
        emit raceSettingsAsked();
        break;
    case MenuItem::Garage:
        emit garageAsked();
        break;
    case MenuItem::Conditions:
        emit conditionsAsked();
        break;
    case MenuItem::Telemetry:
        emit telemetryAsked();
        break;
    case MenuItem::Replay:
        // One that is open goes on where it was
        if (rerun_)
            setPaused(false);
        else
            openReplay();
        break;
    case MenuItem::Multiplayer:
        emit multiplayerAsked();
        break;
    case MenuItem::Settings:
        emit settingsAsked();
        break;
    case MenuItem::LeaveRace:
        leaveRoomRace();
        break;
    case MenuItem::MainMenu:
        emit titleAsked();
        break;
    }
}

void SceneControls::setTitle(bool shown) {
    if (shown == title_)
        return;
    title_ = shown;
    if (shown)
        titleCamera_.reset();
    emit titleChanged();
}

void SceneControls::loaded() {
    const bool drives = std::exchange(driveWaits_, false);
    const bool races = std::exchange(raceWaits_, false);
    if (careerAsked_) {
        beginCareer();
        return;
    }
    if (!drives && !races)
        return;
    emit loadingChanged();
    // The screen of careers is one of those pages
    if (!loadProblem_.isEmpty() || !title_ || (settingsOpen_ && !careerDrive_)) {
        dropCareer();
        return;
    }
    if (races)
        startRace();
    else
        drive();
}

void SceneControls::setOthers(std::vector<OtherCars::Kind> kinds, std::size_t cars,
                              std::optional<double> apart) {
    // The drive's cars are made of the last ones' data
    setLive(false);
    others_.setContent(std::move(kinds), cars, *track_, apart);
}

void SceneControls::startRace() {
    if (online_ && online_->room().lobby()) {
        // Its seats are for the room's drivers
        problem_ = QStringLiteral("Leave the room first to race the computer's drivers");
        emit problemChanged();
        return;
    }
    if (!careerDrive_)
        carBrowser_->takePick();
    if (loading_) {
        driveWaits_ = false;
        raceWaits_ = true;
        emit loadingChanged();
        return;
    }
    if (data_)
        emit fieldAsked(raceWanted().opponents);
}

void SceneControls::raceReady() {
    if (!data_ || !others_.about()) {
        dropCareer();
        return;
    }
    setAutopilot(false);
    const std::optional<RunningRace> again = std::exchange(again_, std::nullopt);
    race_ = {raceWanted(), again && again->qualified ? again->seed : std::random_device{}(),
             again ? again->qualified : std::nullopt};
    // The show goes down the grid itself
    race_->setup.gridShown = careerDrive_ && settings_.preRaceShow;
    qualifying_ = !again && qualifyingWanted() > 0.0;
    if (careerDrive_) {
        careers_.drives();
        careerDrive_->begin(settings_.realism);
    }
    setLive(true);
}

void SceneControls::drive() {
    // Straight from the car browser: in the car picked there
    if (!careerDrive_)
        carBrowser_->takePick();
    if (loading_) {
        raceWaits_ = false;
        if (!std::exchange(driveWaits_, true))
            emit loadingChanged();
        return;
    }
    if (!data_)
        return;
    again_.reset();
    setAutopilot(false);
    setLive(true);
}

void SceneControls::toTitle() {
    setLive(false);
    setFlying(false);
    setDriving(false);
    setTitle(true);
    if (!std::exchange(careerBack_, false))
        return;
    careers_.askScreen();
    if (!ownCar_.empty())
        emit loadAsked(QString::fromStdString(ownCar_), {});
}

void SceneControls::askCareer(const std::string& id, CareerDrive::Mode mode) {
    if (online_ && online_->room().lobby()) {
        problem_ = QStringLiteral("Leave the room first to go on with your career");
        emit problemChanged();
        return;
    }
    const career::Career* career = careers_.save().find(id);
    const std::optional<CareerDrive::Place> at =
        career != nullptr ? CareerDrive::placeOf(*career, mode) : std::nullopt;
    if (!at)
        return;
    const career::Installed& here = careers_.pages().here();
    const std::optional<std::string> inCar = here.car(at->car);
    const std::optional<std::string> on = here.circuit(at->circuit);
    if (!inCar || !on)
        return;
    driveWaits_ = raceWaits_ = false;
    again_.reset();
    careerAsked_ = {.career = id, .mode = mode, .car = *inCar, .circuit = *on};
    careers_.setLoading(true);
    // After an earlier round the player's own may still be on its way back
    const std::string own = ownCar_.empty() ? carId_ : ownCar_;
    lentCar_ = *inCar != own ? *inCar : std::string();
    ownCar_ = *inCar != own ? own : std::string();
    if (*on != trackId_)
        lentTrack_ = *on;
    if (loading_ || *inCar != carId_ || *on != trackId_)
        emit loadAsked(QString::fromStdString(*inCar), QString::fromStdString(*on));
    if (!loading_)
        beginCareer();
}

void SceneControls::beginCareer() {
    const CareerAsked asked = *std::exchange(careerAsked_, std::nullopt);
    const career::Career* career = careers_.save().find(asked.career);
    if (!loadProblem_.isEmpty() || !data_ || !title_ || carId_ != asked.car || trackId_ != asked.circuit ||
        career == nullptr || !CareerDrive::placeOf(*career, asked.mode)) {
        careers_.setLoading(false, loadProblem_.isEmpty() ? QStringLiteral("It couldn't be started.")
                                                          : loadProblem_);
        return;
    }
    careerDrive_ = std::make_unique<CareerDrive>(careers_, asked.career, asked.mode, settings_);
    armPreRace();
    if (careerDrive_->races()) {
        startRace();
        return;
    }
    careers_.drives();
    drive();
    live_->measureUsualLap();
}

void SceneControls::dropCareer() {
    if (!careerDrive_)
        return;
    careerDrive_.reset();
    preRace_.arm(std::nullopt);
    careers_.setLoading(false,
                        loadProblem_.isEmpty() ? QStringLiteral("It couldn't be started.") : loadProblem_);
}

std::shared_ptr<const RaceState> SceneControls::raceNow() const {
    return pretended_ ? pretended_ : live_->state().race;
}

void SceneControls::leaveCareer() {
    if (!careerDrive_)
        return;
    const std::shared_ptr<const RaceState> race = raceNow();
    careerDrive_->leave(race.get(), raceDrivers().codes);
    careerDrive_.reset();
    preRace_.arm(std::nullopt);
    careerBack_ = true;
    calibration_.clear();
    emit calibrationChanged();
}

void SceneControls::followCareer() {
    if (!careerDrive_)
        return;
    const DriveState& now = live_->state();
    const bool recorded = careerDrive_->recorded();
    careerDrive_->see(raceNow(), raceDrivers().codes, settings_.realism);
    if (!careerDrive_->races() && now.usualLap)
        careerDrive_->usualLap(*now.usualLap);
    if (careerDrive_->aim() != shownAim_)
        armPreRace();
    // Without a restart now
    if (recorded != careerDrive_->recorded())
        emit menuItemsChanged();
    QVariantMap calibration = careerDrive_->calibration();
    if (calibration != calibration_) {
        calibration_ = std::move(calibration);
        emit calibrationChanged();
    }
}

void SceneControls::armPreRace() {
    shownAim_ = careerDrive_->aim();
    std::optional<ShowModel::Car> car;
    if (!careerDrive_->races() && data_) {
        const ContentCar* listed = game_ ? game_->car(carId_) : nullptr;
        car = {.title = QString::fromStdString(listed != nullptr ? listed->title : data_->name),
               .classId = QString::fromStdString(carClass_),
               .year = listed != nullptr ? static_cast<int>(listed->year) : 0,
               .mass = data_->chassis.mass,
               .front = data_->chassis.frontWeight,
               .allWheels = data_->fourWheelDrive.has_value(),
               .frontWheels = data_->frontWheelDrive,
               .limiter = data_->gearbox.limiter,
               .aim = shownAim_};
    }
    preRace_.arm(careerDrive_->show(), std::move(car));
}

void SceneControls::followPreRace(double seconds) {
    if (!careerDrive_)
        return;
    const DriveState& now = live_->state();
    const std::shared_ptr<const RaceState> race = raceNow();
    PreRaceShow::Frame frame{.seconds = stopped() ? 0.0 : seconds,
                             .allowed = !rerun_,
                             .suppressed = !settings_.preRaceShow,
                             // Only as it begins
                             .qualifying =
                                 now.qualifying && now.qualifying->left > qualifyingWanted() * 60.0 - 1.0,
                             .atLights = race != nullptr && race->phase == RaceState::Phase::Lights,
                             .playerS = now.place.s,
                             .musicExpected = music_.showExpected()};
    if (const std::optional<double> at = music_.showAt())
        frame.music = *at - preRace_.musicFrom();
    if (!race_)
        frame.practice = std::abs(now.place.forwards) * 3.6 < 3.0 ? PreRaceShow::Frame::Practice::Standing
                                                                  : PreRaceShow::Frame::Practice::Moving;
    if (frame.atLights && !preRace_.playing() && preRace_.wantsGrid())
        for (const RaceState::Standing& it : race->order) {
            const auto lap = std::ranges::find(race->qualifiers, it.car, &RaceState::Qualifier::car);
            frame.grid.push_back({.car = it.car,
                                  .player = it.player,
                                  .lap = lap != race->qualifiers.end() ? lap->lap : std::nullopt});
        }
    const bool was = preRace_.playing();
    preRace_.update(frame,
                    {.air = now.air,
                     .road = now.road,
                     .rain = js::round(weather_.rain * 20.0) / 20.0,
                     .humidity = startWeather().humidity(),
                     .water = weather_.lineWater,
                     .wind = weather_.wind,
                     .compound = now.compound,
                     .oneTyre = !data_->garage.onlyTyre.empty(),
                     .speedUnit = settings_.speedUnit == "mph" ? hud::SpeedUnit::Mph : hud::SpeedUnit::Kmh,
                     .temperatureUnit = settings_.temperatureUnit == "f" ? hud::TemperatureUnit::Fahrenheit
                                                                         : hud::TemperatureUnit::Celsius});
    if (!was && preRace_.playing())
        live_->setPaused(true);
    leavePreRace();
}

void SceneControls::leavePreRace() {
    if (!preRace_.takeEnd() || !live_)
        return;
    live_->setPaused(waiting());
    camera_.reset();
    // What ended it is still down
    holdButtons();
}

void SceneControls::aimPreRace(const CarPose& car, const CarShape& shape, SceneState& state) {
    const auto place = [](const Matrix& of) { return Vector3{of[12], of[13], of[14]}; };
    const std::vector<OtherCars::Seen> others = others_.seen();
    const std::optional<std::size_t> wheel = rig_->wheel(kLeftFront);
    PreRaceShow::Cars cars{
        .player = PreRaceShow::Cars::Car{column(CarRig::axes(car, shape), 3), car.orientation},
        .placeOf = [&](std::size_t of) -> std::optional<Vector3> {
            if (of == others_.count())
                return column(CarRig::axes(car, shape), 3);
            const auto found = std::ranges::find(others, of, &OtherCars::Seen::car);
            return found != others.end() ? std::optional(found->pose->position) : std::nullopt;
        },
        .haze = skyLight(sky_).light.haze[3]};
    if (wheel)
        cars.frontWheel = place(rig_->pose(car, shape)[*wheel]);
    const std::optional<ShowView> view = preRace_.view(picture_.width / std::max(picture_.height, 1.0), cars);
    if (!view)
        return;
    state.camera = cameraAt(single(view->position), single(view->lookAt), {0.0F, 1.0F, 0.0F},
                            static_cast<float>(view->fieldOfViewDeg * kPerDegree));
    state.carPlace = {view->lookAt.x, view->lookAt.y, view->lookAt.z};
}

RaceSetup SceneControls::raceWanted() const {
    return careerDrive_ && careerDrive_->races() ? careerDrive_->setup(settings_, carClass_)
                                                 : raceSetup(settings_, carClass_);
}

double SceneControls::qualifyingWanted() const {
    return careerDrive_ && careerDrive_->races() ? careerDrive_->plan()->qualifying
                                                 : settings_.race.qualifying;
}

RaceDrivers SceneControls::raceDrivers() const {
    if (roomRacing()) {
        RaceDrivers out{.codes = std::vector<std::string>(OnlineSession::kNumbers),
                        .colours = std::vector<std::uint32_t>(OnlineSession::kNumbers),
                        .playerColour = settings_.driverColour,
                        .computers = std::vector<bool>(OnlineSession::kNumbers)};
        const std::vector<net::RoomRace::Driver> drivers = online_->desk().race()->drivers();
        const std::vector<std::size_t> numbers = online_->numbers();
        for (std::size_t i = 0; i < drivers.size(); i++) {
            out.codes[numbers[i]] = drivers[i].code;
            out.computers[numbers[i]] = net::isComputerId(drivers[i].peer);
            out.colours[numbers[i]] = QColor(QString::fromStdString(drivers[i].colour)).rgb() & 0xFFFFFFU;
        }
        return out;
    }
    if (online_ && online_->road() != nullptr) {
        RaceDrivers out{.codes = {}, .playerColour = settings_.driverColour};
        for (const net::SharedRoad::Seat& seat : online_->road()->seats()) {
            out.codes.push_back(seat.info.code);
            out.colours.push_back(QColor(QString::fromStdString(seat.info.colour)).rgb() & 0xFFFFFFU);
        }
        out.codes.push_back(settings_.driverCode);
        return out;
    }
    if (!careerDrive_ || !careerDrive_->races())
        return RaceDrivers::of(settings_, others_.count() + 1);
    RaceDrivers out = RaceDrivers::of(settings_, careerDrive_->drivers());
    out.named = careerDrive_->show().drivers;
    return out;
}

PlayerSettings SceneControls::daySettings() const {
    if (careerDrive_)
        return careerDrive_->day(settings_);
    PlayerSettings day = settings_;
    if (online_ && online_->room().isHost()) {
        // What the host has chosen for the room; the player's own stays as it is
        const net::RoomSettings& room = online_->room().settings();
        if (room.weather && *room.weather != day.weather) {
            day.weather = *room.weather;
            day.forecast.clear();
        }
        if (room.timeOfDay) {
            day.timeOfDay = *room.timeOfDay;
            day.timeOfDayChosen = true;
        }
        day.timeScale = room.timePace.value_or(day.timeScale);
    }
    return day;
}

std::optional<career::Championship> SceneControls::championship() {
    const std::shared_ptr<const RaceState> race = raceNow();
    if (!careerDrive_ || race == nullptr || race->results.empty())
        return std::nullopt;
    return careerDrive_->championship(*race, raceDrivers().codes);
}

QVariantMap SceneControls::careerRound() const {
    if (!careerDrive_ || !live_)
        return {};
    const std::shared_ptr<const RaceState> race = raceNow();
    QVariantMap out = careerDrive_->panel(race.get(), raceDrivers().codes);
    out["driven"] = true;
    out["restarts"] = careerDrive_->canRestart();
    if (careerDrive_->races())
        out["left"] = careerDrive_->mulligansLeft();
    return out;
}

void SceneControls::frameTitle(double frameX, double space) {
    titleCamera_.frame(frameX, space);
}

void SceneControls::setOdometerShown(bool shown) {
    if (shown == odometerShown_)
        return;
    odometerShown_ = shown;
    emit odometerShownChanged();
}

void SceneControls::setUsageShown(bool shown) {
    if (shown == usageShown_)
        return;
    usageShown_ = shown;
    emit usageShownChanged();
}

void SceneControls::setUsage(const QString& usage) {
    if (usage == usage_)
        return;
    usage_ = usage;
    emit usageChanged();
}

void SceneControls::setSpeedUnit(const QString& unit) {
    if (unit != "kmh" && unit != "mph")
        return;
    if (unit.toStdString() == settings_.speedUnit)
        return;
    settings_.speedUnit = unit.toStdString();
    hud_.setUnit(unit == "mph" ? hud::SpeedUnit::Mph : hud::SpeedUnit::Kmh);
    saveSettings();
    emit speedUnitChanged();
}

SceneControls::Seat SceneControls::keptSeat(const std::string& view) const {
    const Seat seat = drivingViewNamed(view).value_or(Seat::Chase);
    return hasView(seat) ? seat : Seat::Chase;
}

void SceneControls::seatAsKept() {
    backTo_.reset();
    if (settings_.camera)
        seat_ = keptSeat(*settings_.camera);
    else if (!hasView(seat_))
        seat_ = Seat::Chase;
    emit seatChanged();
}

void SceneControls::useSettings(SettingsFile file) {
    settingsFile_ = std::move(file);
    settings_ = settingsFile_->load();
    if (!settingsFile_->problem().empty()) {
        problem_ = QString::fromStdString(settingsFile_->problem());
        emit problemChanged();
    }
    seatAsKept();
    // The car and circuit in use count as driven once the settings are read, as in the web
    PlayerSettings next = settings_;
    if (!carId_.empty())
        next.library = withRecent(next.library, LibraryKind::Cars, carId_);
    if (!trackId_.empty())
        next.library = withRecent(next.library, LibraryKind::Circuits, trackId_);
    if (next != settings_) {
        settings_ = next;
        saveSettings();
    }
    turnForceFeedback(settings_.wheel.ffbEnabled);
    hud_.setUnit(settings_.speedUnit == "mph" ? hud::SpeedUnit::Mph : hud::SpeedUnit::Kmh);
    hud_.setMapLocal(settings_.mapMode == "local");
    hud_.setLayout(settings_.hudLayout);
    hud_.gameModel().setSettings(settings_.gtLike, settings_.accLike, settings_.towerGaps == "leader");
    hud_.otherModel().setGaps(settings_.towerGaps == "leader");
    mfd_->setRadarSheet(hud_.gameModel().wantsRadarSheet());
    hudEditor_.setSaved(settings_.hudParts);
    hud_.setPressureUnit(settings_.pressureUnit == "psi" ? hud::PressureUnit::Psi : hud::PressureUnit::Bar);
    hud_.setLapsTold(settings_.lapSummary);
    hud_.setSuspensionShown(settings_.suspensionCard);
    hud_.setNoticesCompact(settings_.noticeSize == "compact");
    hud_.setTemperatureUnit(fahrenheit() ? hud::TemperatureUnit::Fahrenheit : hud::TemperatureUnit::Celsius);
    hud_.setMessages(settings_.raceMessages == "penalties" ? hud::RaceMessages::Penalties
                                                           : hud::RaceMessages::All);
    refreshCareers();
    emit speedUnitChanged();
    // The player's own aid levels are kept per assist preset
    loadSetup();
    startDay();
    applySettings();
    mfd_->start();
    emit settingsChanged();
}

namespace {

QVariantMap mapOf(const PlayerSettings& settings) {
    QVariantMap out;
    for (const auto& [name, value] : settingFields(settings))
        out.insert(QString::fromStdString(name), std::visit([](const auto& v) -> QVariant {
                       if constexpr (std::is_same_v<std::decay_t<decltype(v)>, std::string>)
                           return QString::fromStdString(v);
                       else
                           return QVariant(v);
                   }, value));
    return out;
}

} // namespace

QVariantMap SceneControls::settingValues() const {
    PlayerSettings shown = settings_;
    shown.wheel = playerWheel();
    return mapOf(shown);
}

QVariantMap SceneControls::settingDefaults() const {
    // With no wheel type chosen the wheel shows as its base fills it (settingValues), and so do its defaults: a row
    // the player never touched isn't marked as changed
    PlayerSettings defaults;
    // What follows the quality defaults to the chosen one's
    defaults.carMirrors = settings_.quality != "low";
    if (!settings_.wheel.typeChosen)
        defaults.wheel = wheelForBase(defaults.wheel, "belt_gear");
    return mapOf(defaults);
}

void SceneControls::setSettings(const QVariantMap& changes) {
    PlayerSettings next = settings_;
    for (auto it = changes.begin(); it != changes.end(); ++it) {
        const std::string key = it.key().toStdString();
        // The base's own values become the player's, typed, so a value set equal to the web's default stays
        if (key.starts_with("wheel.") && key != "wheel.ffbEnabled" && key != "wheel.type" && !next.wheel.typeChosen) {
            next.wheel = playerWheel();
            next.wheel.typeChosen = true;
        }
        const QVariant& v = it.value();
        // Given by the player: a made-up name takes its code with it, and either ends that
        if (key == "profile.name") {
            nameDriver(next, v.toString().toStdString());
            continue;
        }
        if (key == "profile.code")
            next.driverNameMadeUp = false;
        SettingValue value;
        if (v.typeId() == QMetaType::Bool)
            value = v.toBool();
        else if (v.typeId() == QMetaType::QString)
            value = v.toString().toStdString();
        else if (v.isNull())
            value = std::string();
        else
            value = v.toDouble();
        if (!setSettingField(next, key, value))
            qWarning("Settings: %s can't be %s", qPrintable(it.key()), qPrintable(v.toString()));
    }
    changeSettings(next);
}

WheelSettings SceneControls::playerWheel() const {
    // The wheels known here are all belt or gear driven (Logitech's): theirs where the player chose no type
    return wheelForBase(settings_.wheel, "belt_gear");
}

void SceneControls::useGarage(GarageFile file) {
    garageFile_ = std::move(file);
    loadSetup();
}

void SceneControls::useLaps(std::optional<LapFiles> files) {
    waitForLap();
    laps_ = std::move(files);
    lapClass_.clear();
    keptBest_.reset();
    hud_.setBest(nullptr);
    bests_.clear();
    emit bestLapsChanged();
    if (laps_)
        lapWritten_ = std::async(std::launch::async, [files = *laps_] { return Written{{}, files.bests()}; });
}

void SceneControls::followLaps() {
    if (lapWritten_.valid() && lapWritten_.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
        waitForLap();
}

void SceneControls::useRecord(std::optional<DriverRecord> record) {
    record_ = std::move(record);
    emit recordChanged();
}

void SceneControls::saveRecord() {
    try {
        record_->save();
    } catch (const std::exception& e) {
        problem_ = QString::fromUtf8(e.what());
        emit problemChanged();
    }
    emit recordChanged();
}

void SceneControls::followStint() {
    const bool drives = live_ && !livePaused_ && !rerun_;
    if (drives == stint_.has_value())
        return;
    if (drives) {
        stint_ = {Clock::now(), carId_, trackId_};
        return;
    }
    const Stint stint = *std::exchange(stint_, std::nullopt);
    // As for laps: what isn't in the list has no name to keep it under
    if (!record_ || stint.carId.empty() || stint.trackId.empty())
        return;
    record_->drove(std::chrono::duration<double>(Clock::now() - stint.since).count(), stint.carId,
                   stint.trackId);
    saveRecord();
}

void SceneControls::keepRace(const RaceState* race) {
    std::optional<RaceRecord> now;
    if (race != nullptr && race->phase == RaceState::Phase::Finished)
        now = raceRecordOf(race->results, race->closed);
    if (!now || !record_ || carId_.empty() || trackId_.empty()) {
        // The next result is another race's
        raceKept_.reset();
        return;
    }
    const bool fastest = playerHasFastest(race->results);
    if (raceKept_) {
        now->id = raceKept_->id;
        now->at = raceKept_->at;
    } else {
        const qint64 ms = QDateTime::currentMSecsSinceEpoch();
        now->id = QString::number(ms, 36).toStdString() + "-" + std::to_string(runId_);
        now->at = static_cast<double>(ms);
    }
    now->carId = carId_;
    now->trackId = trackId_;
    if (now == raceKept_ && fastest == raceFastest_)
        return;
    raceKept_ = now;
    raceFastest_ = fastest;
    record_->raced(*now, fastest);
    saveRecord();
}

QVariantList SceneControls::recentRaces() const {
    constexpr std::size_t kShown = 5;
    QVariantList out;
    if (!record_)
        return out;
    for (const RaceRecord& race : record_->races()) {
        if (out.size() == kShown)
            break;
        const std::optional<double> gained = placesGained(race);
        out.append(QVariantMap{
            {"date",
             QLocale::c().toString(QDateTime::fromMSecsSinceEpoch(static_cast<qint64>(race.at)).date(),
                                   QStringLiteral("d MMM"))},
            {"circuit", circuitName(race.trackId)},
            {"place", race.finish ? "P" + QString::number(*race.finish) : QStringLiteral("DNF")},
            {"out", !race.finish},
            {"field", race.field},
            {"gained", gained.value_or(0.0)},
            {"moved", gained.has_value()},
            {"best", QString::fromStdString(hud::formatLapTime(race.best))}});
    }
    return out;
}

QVariantList SceneControls::driverTotals() const {
    QVariantList out;
    if (!record_)
        return out;
    // Whole thousands are set apart, as the web's English does
    const QLocale words(QLocale::English, QLocale::UnitedStates);
    const DriverStats& s = record_->stats();
    const auto add = [&](const char* label, const QString& value, bool wide = false) {
        out.append(QVariantMap{{"label", QString::fromLatin1(label)}, {"value", value}, {"wide", wide}});
    };
    const auto whole = [&](double n) { return words.toString(n, 'f', 0); };
    const QString none = QStringLiteral("None yet");
    const double minutes = std::floor(s.driven / 60.0);
    add("Time driven", minutes >= 60.0 ? QStringLiteral("%1 h %2 min")
                                             .arg(whole(std::floor(minutes / 60.0)))
                                             .arg(static_cast<int>(std::fmod(minutes, 60.0)))
                                       : QStringLiteral("%1 min").arg(static_cast<int>(minutes)));
    add("Distance", words.toString(s.distance / 1000.0, 'f', 1) + " km");
    add("Races", whole(s.races));
    add("Wins", whole(s.wins));
    add("Podiums", whole(s.podiums));
    add("Fastest laps", whole(s.fastestLaps));
    const std::optional<double> average = s.averageFinish();
    add("Average finish", average ? "P" + words.toString(*average, 'f', 1) : none);
    add("Retirements", whole(s.races - s.finishes));
    const std::string car = mostDriven(s.cars);
    const std::string track = mostDriven(s.tracks);
    const ContentCar* listed = game_ ? game_->car(car) : nullptr;
    add("Most driven car", car.empty() ? none : QString::fromStdString(listed ? listed->title : car), true);
    add("Most driven circuit", track.empty() ? none : circuitName(track), true);
    return out;
}

QString SceneControls::circuitName(const std::string& id) const {
    const ContentTrack* listed = game_ ? game_->track(id) : nullptr;
    return QString::fromStdString(listed != nullptr ? listed->name : id);
}

QVariantMap SceneControls::personalBest() const {
    const LapOwnerKey own = lapOwner();
    // Another car's never stands in
    const std::vector<CircuitBest> all = bestLapsByCar(bests_, own.trackId, true);
    const auto mine = std::ranges::find_if(
        all, [&](const CircuitBest& b) { return b.vehicle == own.vehicle && b.modCar == own.modCar; });
    if (own.trackId.empty() || mine == all.end())
        return {};
    return {{"time", QString::fromStdString(hud::formatLapTime(mine->time))}, {"older", mine->olderPhysics}};
}

LapOwnerKey SceneControls::lapOwner() const {
    if (!data_)
        return {};
    // As a lap itself would tell of its car
    LapRecording lap;
    lap.trackId = trackId_;
    lap.mod = data_->garageKey.starts_with("mod:");
    if (isLapModCar(data_->garageKey))
        lap.modCar = data_->garageKey;
    return {trackId_, data_->model, lapModCar(lap)};
}

LapConditions SceneControls::lapConditions() const {
    LapConditions out;
    if (!data_)
        return out;
    const AidLevels preset = aidLevels(*data_, settings_.assistPreset);
    out.assists = settings_.assistPreset;
    out.realism = settings_.realism;
    out.revision = lapRevision(data_->model);
    out.compound = kCompoundSlotNames[static_cast<std::size_t>(compound_)];
    out.damage = !race_ && !online_ && others_.count() == 0 && settings_.practiceDamage != "off";
    if (live_) {
        const DriveState& car = live_->state();
        out.assists =
            lapAssists(settings_.assistPreset, car.autopilot ? preset : car.aids, aidLevels(*data_, "pro"));
        out.compound = kCompoundSlotNames[static_cast<std::size_t>(car.compound)];
        out.wet = car.weather && car.weather->lineWater >= kWetLapWater;
    }
    return out;
}

void SceneControls::followLapClass() {
    // A circuit or car from a file that isn't in the list has no name to keep laps under
    if (!laps_ || carId_.empty() || trackId_.empty())
        return;
    const LapConditions now = lapConditions();
    if (std::string name = lapClass(now); name != lapClass_) {
        lapClass_ = std::move(name);
        waitForLap();
        const std::optional<LapRecording> best = laps_->best(lapOwner(), now);
        keptBest_ = best ? std::optional(best->time) : std::nullopt;
        hud_.setBest(best ? &*best : nullptr);
        ghostOfBest(best ? &*best : nullptr);
    }
}

void SceneControls::keepLap(LapRecorder::Lap lap) {
    LapRecording& kept = lap.recording;
    kept.setup = sharedSetupJson(garage_->ofLap());
    lastLap_ = kept;
    if (careerDrive_)
        careerDrive_->lap(kept.time, lap.summary.valid && !lap.summary.autopilot);
    // Written with the stint it is part of
    if (record_ && !carId_.empty() && !trackId_.empty())
        record_->drove(kept.trackLength.value_or(0.0));
    if (kept.samples() > 0) {
        constexpr std::size_t kSessionLaps = 20;
        sessionLaps_.insert(sessionLaps_.begin(), {.lap = kept,
                                                   .valid = lap.summary.valid && !lap.summary.autopilot,
                                                   .number = hud_.lapNumber(lap.summary.lap)});
        if (sessionLaps_.size() > kSessionLaps)
            sessionLaps_.pop_back();
    }
    // Not with other cars about, as in the web version: their tow makes a lap faster. Not on physics V4
    // either, until its laps carry a number of their own (11.12.1)
    if (!laps_ || carId_.empty() || trackId_.empty() || others_.count() > 0 ||
        (live_ && live_->otherPhysics()))
        return;
    const bool counts = lap.summary.valid && !lap.summary.autopilot;
    if (counts && kept.conditions && lapClass(*kept.conditions) == lapClass_ &&
        (!keptBest_ || kept.time < *keptBest_)) {
        keptBest_ = kept.time;
        hud_.setBest(&kept);
        ghostOfBest(&kept);
    }
    waitForLap();
    lapWritten_ =
        std::async(std::launch::async, [files = *laps_, written = std::move(kept), counts]() mutable {
            try {
                files.keepLatest(written);
                if (counts)
                    files.keepBest(written);
                return Written{{}, files.bests()};
            } catch (const std::exception& e) {
                return Written{e.what(), files.bests()};
            }
        });
}

void SceneControls::openTelemetry() {
    waitForLap();
    TelemetryModel::Laps laps{.session = sessionLaps_,
                              .turns = track_->data().turns,
                              .splits = sectorSplits(*track_),
                              .unit =
                                  settings_.speedUnit == "mph" ? hud::SpeedUnit::Mph : hud::SpeedUnit::Kmh};
    if (laps_ && !carId_.empty() && !trackId_.empty()) {
        laps.best = laps_->carBest(lapOwner(), bests_);
        laps.latest = laps_->latest(lapOwner());
    }
    telemetry_.open(std::move(laps));
}

void SceneControls::ghostOfBest(const LapRecording* best) {
    if (ghostChosen_)
        return;
    if (best != nullptr)
        setGhostLap(*best);
    else
        ghost_.clear();
}

void SceneControls::setGhostLap(const LapRecording& lap) {
    ghost_.drive(alignedTo(lap, *track_).lap);
}

void SceneControls::saveLap() {
    if (!lastLap_)
        return;
    try {
        if (ghostFolders_.exports.empty())
            throw std::runtime_error("There is no folder for downloads");
        const std::filesystem::path file = writeGhostFile(ghostFolders_.exports, *lastLap_);
        emit done("Saved as " + QString::fromStdString(file.string()));
    } catch (const std::exception& e) {
        problem_ = QString::fromUtf8(e.what());
        emit problemChanged();
    }
}

QVariantList SceneControls::ghostFiles() const {
    QVariantList out;
    for (const GhostFile& file : lcd::ghostFiles(ghostFolders_.imports, trackId_))
        out.append(QVariantMap{{"id", QString::fromStdString(file.path.string())},
                               {"label", QString::fromStdString(file.lap)}});
    return out;
}

bool SceneControls::raceGhost(const QString& file) {
    const auto choose = [&](bool chosen) {
        ghostChosen_ = chosen;
        ghostChoice_ = chosen ? file : QString();
        emit ghostChanged();
    };
    if (file.isEmpty()) {
        choose(false);
        ghost_.clear();
        emit ghostCarAsked({});
        // Its best is read again
        lapClass_.clear();
        return true;
    }
    const std::optional<LapRecording> lap = readLapFile(file.toStdString());
    if (!lap || lap->trackId != trackId_) {
        problem_ = lap ? QString("That ghost is of another circuit: ") + QString::fromStdString(lap->trackId)
                       : QString("That file has no lap that can be read: ") + file;
        emit problemChanged();
        return false;
    }
    choose(true);
    setGhostLap(*lap);
    // In the shape of the car that drove it, if it is one of the player's
    const std::string car = lapModCar(*lap);
    const ContentCar* listed = game_ ? game_->car(car) : nullptr;
    emit ghostCarAsked(listed != nullptr && !listed->notDrivable ? QString::fromStdString(car) : QString());
    if (!settings_.ghost)
        setSettings({{"ghost", true}});
    return true;
}

void SceneControls::waitForLap() {
    if (!lapWritten_.valid())
        return;
    Written written = lapWritten_.get();
    if (bests_ != written.bests) {
        bests_ = std::move(written.bests);
        refreshBrowsers();
        emit bestLapsChanged();
    }
    if (!written.wrong.empty()) {
        problem_ = QString::fromStdString(written.wrong);
        emit problemChanged();
    }
}

void SceneControls::loadSetup() {
    if (!data_) {
        setup_ = {};
        dials_ = {};
        garage_->setWorld({});
        return;
    }
    const std::vector<SetupGroup>& sheet = data_->garage.sheet;
    const TyreSetup own = ownTyreSetup(*data_, compound_);
    setup_ = {.chassis = ChassisSetup{}, .tyres = own};
    tyresSet_ = false;
    dials_ = {};
    std::vector<GaragePreset> presets;
    if (garageFile_) {
        try {
            setup_.chassis = clampedToSheet(sheet, garageFile_->chassis(data_->garageKey));
            const std::optional<TyreSetup> tyres = garageFile_->tyres(data_->garageKey, sheetTyreRanges(sheet));
            setup_.tyres = tyres.value_or(own);
            tyresSet_ = tyres.has_value();
            presets = garageFile_->presets(data_->garageKey, data_->garage);
            // The player's own levels for the car on its preset go on top of the preset's (the web's `onCar`)
            dials_ = garageFile_->aidLevels(data_->garageKey, settings_.assistPreset, data_->garage);
        } catch (const std::exception& e) {
            problem_ = QString::fromUtf8(e.what());
            emit problemChanged();
        }
    }
    setup_.tuner = shownTuner();
    mfd_->setTuner(setup_.tuner, motorStepsOf(*data_));
    hud_.setTuner(setup_.tuner);
    garage_->setWorld({.car = &*data_,
                       .ownTyres = own,
                       .setup = setup_,
                       .compound = compound_,
                       .aeroPackage = aeroPackage_,
                       .presets = std::move(presets),
                       .pressureUnit = settings_.pressureUnit,
                       .temperatureUnit = settings_.temperatureUnit,
                       .speedUnit = settings_.speedUnit,
                       .assistPreset = settings_.assistPreset});
}

bool SceneControls::keepSetup(const std::function<void(GarageFile&)>& keep) {
    if (!garageFile_ || !data_)
        return true;
    try {
        keep(*garageFile_);
        return true;
    } catch (const std::exception& e) {
        problem_ = QString::fromUtf8(e.what());
        emit problemChanged();
        return false;
    }
}

GarageTuner SceneControls::shownTuner() const {
    if (!data_)
        return {};
    AidLevels aids = aidLevels(*data_, settings_.assistPreset);
    VehicleSetup setup;
    tune(*data_, aids, setup, dials_, settings_.assistPreset == "pro");
    return tunerOf(*data_, aids, setup);
}

void SceneControls::setDials(const GarageTuner& dials) {
    if (!data_)
        return;
    constexpr auto kBias = static_cast<std::size_t>(TunerDial::BrakeBiasPct);
    if (dials[static_cast<std::size_t>(TunerDial::EnergyMode)] && dials_[kBias]) {
        // The mode moves the brakes' share that the driver chose, as in the car
        const bool pro = settings_.assistPreset == "pro";
        AidLevels aids;
        VehicleSetup setup;
        tune(*data_, aids, setup, dials_, pro);
        tune(*data_, aids, setup, dials, pro);
        dials_[kBias] = tunerOf(*data_, aids, setup)[kBias];
    }
    for (std::size_t i = 0; i < kTunerDials; i++)
        if (dials[i] && std::isfinite(*dials[i]))
            dials_[i] = dials[i];
    if (live_)
        live_->ask([dials](DrivenCar& car) { car.setTuner(dials); });
    setup_.tuner = shownTuner();
    mfd_->setTuner(setup_.tuner, motorStepsOf(*data_));
    hud_.setTuner(setup_.tuner);
    // The aid levels it touched, as the car then has them (the web's `onPlayer`)
    GarageTuner touched{};
    bool any = false;
    for (const TunerDial dial : kAidDials) {
        const auto i = static_cast<std::size_t>(dial);
        if (dials[i] && setup_.tuner[i]) {
            touched[i] = setup_.tuner[i];
            any = true;
        }
    }
    if (any)
        keepSetup([&](GarageFile& file) {
            file.keepAidLevels(data_->garageKey, settings_.assistPreset, touched, data_->garage);
        });
    garage_->setTuner(setup_.tuner);
}

void SceneControls::putSetupOn() {
    if (!live_ || !data_)
        return;
    // The car's own pressures stay as they are unless a tyre setup was kept or changed (the sheet's are rounded)
    live_->ask([setup = setup_, tyres = tyresSet_, compound = compound_, package = aeroPackage_](DrivenCar& car) {
        if (compound != car.compound())
            car.fitCompound(compound);
        car.setAeroPackage(package);
        if (tyres)
            car.setTyres(setup.tyres);
        car.setChassis(setup.chassis);
    });
}

void SceneControls::applySettings() {
    // From the next drive; the command line's `--physics` wins
    useOtherPhysics(settings_.physics == "v4" ? &v4::v4PhysicsFor : nullptr);
    if (downloads_.allowed() != settings_.downloads ||
        downloads_.server().toStdString() != settings_.contentServer) {
        downloads_.setServer(QString::fromStdString(settings_.contentServer), settings_.downloads);
        // Offered, or not, from another server
        askedServer_.reset();
        browsing_.reset();
        refreshBrowsers();
        refreshCareers();
    }
    const std::vector<std::string>& limiter = keysOf(settings_.keys, KeyAction::PitLimiter);
    const std::vector<std::string>& autopilotKeys = keysOf(settings_.keys, KeyAction::Autopilot);
    autopilotKey_ = autopilotKeys.empty() ? QString() : bindings_->nameOf(autopilotKeys.front());
    hud_.setLimiterKey(limiter.empty() ? "" : bindings_->nameOf(limiter.front()).toStdString());
    controls_.pad = padTuning(settings_.pad);
    controls_.keys = keyTuning(settings_.keyboard, settings_.assistPreset);
    controls_.keys.hasClutch = !keysOf(settings_.keys, KeyAction::Clutch).empty();
    keyActions_ = keyLookup(settings_.keys);
    controls_.wheel.tuning = wheelTuning(playerWheel());
    if (!live_)
        return;
    live_->ask([assist = assistSettings(controls_.pad, controls_.keys),
                aids = aidLevels(*data_, settings_.assistPreset), gearbox = settings_.autoGearbox,
                clutch = settings_.autoClutch, overtake = settings_.autoOvertake,
                stick = settings_.gamepadAssist, dials = dials_, pro = settings_.assistPreset == "pro",
                neutral = !settings_.autoGearbox &&
                          (!settings_.autoClutch || settings_.race.launch == "manual")](DrivenCar& car) {
        car.restsInNeutral = neutral;
        car.steeringAssist().settings = assist;
        car.aids = aids;
        car.onPro = pro;
        car.setTuner(dials);
        car.automaticGearbox = gearbox;
        car.automaticClutch = clutch;
        car.automaticOvertake = overtake;
        car.stickAssist = stick;
    });
    const RealismLevel level = realismOf(settings_.realism);
    live_->setRealism(level.physics, level.coldStarts);
    // A race has its own
    if (!race_ && !roomRacing())
        live_->askCrew([level = damageLevelNamed(settings_.practiceDamage)](PitCrew& crew) {
            crew.damage().level = level;
        });
    if (feel_)
        live_->setForceSettings(forceSettings());
}

void SceneControls::startInPits(double metres) {
    if (!live_)
        return;
    live_->askCrew([metres](PitCrew& crew) {
        const PitBox* box = crew.stops().box();
        if (box == nullptr)
            return;
        PitOrders orders = crew.stops().orders();
        orders.boxing = true;
        crew.stops().order(orders);
        if (metres > 0.0)
            crew.car().toPitLane(box->laneM - metres);
        else
            crew.car().toPitBox(box->index);
    });
}

void SceneControls::hitCar(std::string_view side, double speed) {
    if (!live_)
        return;
    CarDamage::Hit hit;
    hit.speed = speed;
    hit.forward = side == "front" ? 2.0 : side == "rear" ? -2.0 : 0.0;
    hit.left = side == "left" ? 0.9 : side == "right" ? -0.9 : 0.0;
    live_->askCrew([hit](PitCrew& crew) {
        crew.damage().level = DamageLevel::Full;
        crew.damage().hit(hit);
    });
}

void SceneControls::askTow() {
    if (live_)
        live_->askCrew([](PitCrew& crew) { crew.askTow(); });
}

bool SceneControls::towOffered() const {
    const auto& recovery = live_->state().recovery;
    return recovery && recovery->found && recovery->found->offered && !recovery->left;
}

bool SceneControls::towHeld(const ButtonActions::Frame& actions) const {
    return keys_.down(keyActions_, KeyAction::TowToPit) || has(actions.held, PadAction::TowToPit) ||
           (restartHeld_ && has(actions.held, PadAction::Restart));
}

void SceneControls::takeFitted(const DriveState& car) {
    const int stops = car.pit ? car.pit->stops : 0;
    if (std::exchange(stopsSeen_, stops) >= stops || car.compound == compound_)
        return;
    compound_ = car.compound;
    const TyreSetup own = ownTyreSetup(*data_, compound_);
    if (!tyresSet_)
        setup_.tyres = own;
    garage_->setFitted(compound_, own, !tyresSet_);
}

void SceneControls::changeSettings(const PlayerSettings& settings) {
    if (settings == settings_)
        return;
    const PlayerSettings before = std::exchange(settings_, settings);
    if (settings_.speedUnit != before.speedUnit) {
        hud_.setUnit(settings_.speedUnit == "mph" ? hud::SpeedUnit::Mph : hud::SpeedUnit::Kmh);
        emit speedUnitChanged();
    }
    hud_.setMapLocal(settings_.mapMode == "local");
    hud_.setLayout(settings_.hudLayout);
    hud_.gameModel().setSettings(settings_.gtLike, settings_.accLike, settings_.towerGaps == "leader");
    hud_.otherModel().setGaps(settings_.towerGaps == "leader");
    mfd_->setRadarSheet(hud_.gameModel().wantsRadarSheet());
    hudEditor_.setSaved(settings_.hudParts);
    hud_.setPressureUnit(settings_.pressureUnit == "psi" ? hud::PressureUnit::Psi : hud::PressureUnit::Bar);
    hud_.setLapsTold(settings_.lapSummary);
    hud_.setSuspensionShown(settings_.suspensionCard);
    hud_.setNoticesCompact(settings_.noticeSize == "compact");
    hud_.setTemperatureUnit(fahrenheit() ? hud::TemperatureUnit::Fahrenheit : hud::TemperatureUnit::Celsius);
    hud_.setMessages(settings_.raceMessages == "penalties" ? hud::RaceMessages::Penalties
                                                           : hud::RaceMessages::All);
    if (settings_.wheel.ffbEnabled != before.wheel.ffbEnabled)
        turnForceFeedback(settings_.wheel.ffbEnabled);
    // Another preset chosen: its own levels on the car, now and next time (the web's `presetChosen`)
    if (settings_.assistPreset != before.assistPreset && data_) {
        keepSetup([&](GarageFile& file) { file.forgetAidLevels(data_->garageKey, settings_.assistPreset, data_->garage); });
        for (const TunerDial dial : kAidDials)
            dials_[static_cast<std::size_t>(dial)] = std::nullopt;
    }
    garage_->setAssistPreset(settings_.assistPreset);
    if (settings_.pressureUnit != before.pressureUnit)
        garage_->setPressureUnit(settings_.pressureUnit);
    garage_->setTemperatureUnit(settings_.temperatureUnit);
    garage_->setSpeedUnit(settings_.speedUnit);
    if (settings_.camera != before.camera && settings_.camera) {
        const Seat seat = keptSeat(*settings_.camera);
        backTo_.reset();
        if (seat != seat_) {
            seat_ = seat;
            emit seatChanged();
        }
    }
    if (settings_.timeOfDay != before.timeOfDay || settings_.timeScale != before.timeScale ||
        settings_.timeOfDayChosen != before.timeOfDayChosen || settings_.weather != before.weather ||
        settings_.weatherSeed != before.weatherSeed || settings_.forecast != before.forecast ||
        settings_.forecastSeconds != before.forecastSeconds || settings_.grip != before.grip ||
        settings_.gripPace != before.gripPace)
        startDay();
    applySettings();
    saveSettings();
    setup_.tuner = shownTuner();
    mfd_->setTuner(setup_.tuner, motorStepsOf(*data_));
    hud_.setTuner(setup_.tuner);
    garage_->setTuner(setup_.tuner);
}

void SceneControls::saveSettings() {
    emit settingsChanged();
    if (!settingsFile_)
        return;
    try {
        settingsFile_->save(settings_);
    } catch (const std::exception& e) {
        problem_ = QString::fromUtf8(e.what());
        emit problemChanged();
    }
}

void SceneControls::stopFeeling() {
    if (live_)
        live_->setForce(nullptr);
    feel_.reset();
}

void SceneControls::feel() {
    // The force is worked out on the drive's thread while the player's hands are on the wheel; here it is
    // only whether there is one
    const bool wanted = forceFeedback_ && live_ && wheel_ && !wheelBusy_;
    if (feel_ && (!wanted || feel_->failed() || feelDevice_ != wheel_->device)) {
        const bool lost = feel_->failed();
        stopFeeling();
        if (lost) {
            problem_ = "The wheel stopped taking force";
            emit problemChanged();
            setForceFeedback(false);
            return;
        }
    }
    if (!wanted || feel_)
        return;
    try {
        feel_ = std::make_unique<ForceFeedback>(wheel_->device, kDrivingForce);
    } catch (const std::exception& e) {
        problem_ = QString::fromUtf8(e.what());
        emit problemChanged();
        setForceFeedback(false);
        return;
    }
    feelDevice_ = wheel_->device;
    live_->setForce(feel_.get(), forceSettings());
}

void SceneControls::setAutopilot(bool drives) {
    if (drives == autopilot() || (drives && !data_))
        return;
    autopilot_ = drives;
    if (!live_) {
        setLive(true);
        return;
    }
    live_->ask([drives](DrivenCar& car) { car.autopilotDrives = drives; });
    emit autopilotChanged();
}

std::optional<double> SceneControls::playerSteering() const {
    return live_ ? std::optional(live_->state().pose.steering) : std::nullopt;
}

std::optional<DriveStats> SceneControls::driveStats() const {
    return live_ ? std::optional(live_->stats()) : std::nullopt;
}

void SceneControls::readInstruments(const DriveState& car) {
    // Ten times a second: each change draws the interface again
    if (car.steps < instrumentsAt_ + static_cast<std::uint64_t>(0.1 / kVehicleStep))
        return;
    instrumentsAt_ = car.steps;
    const auto time = [](double ms) {
        const int seconds = static_cast<int>(ms / 1000.0);
        return QString("%1:%2").arg(seconds / 60).arg(ms / 1000.0 - seconds / 60 * 60, 4, 'f', 1, QChar('0'));
    };
    const QString gear = car.gear == 0 ? "N" : car.gear < 0 ? "R" : QString::number(car.gear);
    instruments_ = QString("%1 km/h, gear %2, %3 rpm, lap %4: %5")
                       .arg(std::abs(car.place.forwards) * 3.6, 0, 'f', 0)
                       .arg(gear)
                       .arg(car.engineRpm, 0, 'f', 0)
                       .arg(car.times.lap)
                       .arg(time(car.times.now));
    if (car.times.last)
        instruments_ += QString(" (last %1)").arg(time(*car.times.last));
    emit instrumentsChanged();
}

std::optional<std::string> SceneControls::circuitsOwnTime() const {
    const ContentTrack* track = game_ ? game_->track(trackId_) : nullptr;
    return track != nullptr ? track->defaultTimeOfDay : std::nullopt;
}

QString SceneControls::timeOfDay() const {
    // None of them for an hour given
    return givenHour_ ? QString() : QString::fromStdString(timeOfDayOn(settings_, circuitsOwnTime()));
}

QString SceneControls::circuitTime() const {
    return QString::fromStdString(circuitsOwnTime().value_or(""));
}

double SceneControls::hourOfTime(const QString& id) const {
    return hourOf(id.toStdString()).value_or(0.0);
}

double SceneControls::startHour() const {
    if (givenHour_)
        return *givenHour_;
    return hourOf(timeOfDayOn(daySettings(), circuitsOwnTime())).value_or(kUsualHour);
}

void SceneControls::startAt(double hour) {
    givenHour_ = hour;
    startDay();
}

void SceneControls::chooseTimeOfDay(const QString& id) {
    if (!hourOf(id.toStdString()))
        return;
    const PlayerSettings next = withTimeOfDay(settings_, id.toStdString(), circuitsOwnTime());
    const bool given = givenHour_.has_value();
    givenHour_.reset();
    lights_.leaveToGame();
    if (next == settings_ && given)
        startDay();
    changeSettings(next);
}

QString SceneControls::weather() const {
    return givenWeather_ ? QString::fromUtf8(kWeatherNames[static_cast<std::size_t>(*givenWeather_)])
                         : QString::fromStdString(settings_.weather);
}

void SceneControls::chooseWeather(const QString& name) {
    if (!weatherOf(name.toStdString()))
        return;
    PlayerSettings next = settings_;
    next.weather = name.toStdString();
    // In place of the player's own forecast
    next.forecast.clear();
    // Other weather each time it is chosen
    if (next.weather == "dynamic")
        next.weatherSeed = 1 + QRandomGenerator::global()->bounded(9999);
    const bool given = givenWeather_.has_value();
    givenWeather_.reset();
    lights_.leaveToGame();
    if (next == settings_ && given)
        startDay();
    changeSettings(next);
}

QVariantList SceneControls::forecast() const {
    const Forecast nodes =
        settings_.forecast.empty() || givenWeather_
            ? usualForecast(givenWeather_.value_or(weatherOf(settings_.weather).value_or(WeatherKind::Clear)),
                            startHour(), settings_.weatherSeed)
            : settings_.forecast;
    QVariantList out;
    for (const ForecastNode& node : nodes) {
        const std::string_view sky = kSkyCovers[node.sky].label;
        out.append(QVariantMap{{"sky", QString::fromUtf8(sky.data(), static_cast<qsizetype>(sky.size()))},
                               {"rain", node.rainChance},
                               {"air", node.air}});
    }
    return out;
}

bool SceneControls::ownForecast() const {
    return !givenWeather_ && !settings_.forecast.empty();
}

void SceneControls::startIn(WeatherKind kind) {
    givenWeather_ = kind;
    startDay();
}

Weather SceneControls::startWeather() const {
    if (roomWeather_)
        return {track_->length(), *roomWeather_};
    const PlayerSettings day = daySettings();
    return {track_->length(),
            {.kind = givenWeather_.value_or(weatherOf(day.weather).value_or(WeatherKind::Clear)),
             .hour = startHour(),
             .pace = day.timeScale,
             .seed = day.weatherSeed,
             .forecast = givenWeather_ ? Forecast{} : day.forecast,
             .forecastSeconds = day.forecastSeconds,
             .rubber = rubberOf(day.grip).value_or(kUsualRubber),
             .rubberPace = day.gripPace}};
}

void SceneControls::newSky() {
    skyAt_ = {};
    // No rain is left from the weather before
    glassWater_.clear();
    wiperSwitch_ = {};
    clouds_.reset();
}

void SceneControls::startDay() {
    newSky();
    if (live_)
        live_->ask([weather = startWeather()](DrivenCar& car) { car.setWeather(weather); });
    emit conditionsChanged();
}

void SceneControls::followDay(Clock::time_point now) {
    // Ten times a second, as the web: shadows then don't crawl in every frame
    if (now - skyAt_ < std::chrono::milliseconds(100))
        return;
    skyAt_ = now;
    const DriveState* car = live_ ? &live_->state() : nullptr;
    double air = 0.0;
    double road = 0.0;
    if (car != nullptr && car->weather) {
        weather_ = *car->weather;
        air = car->air;
        road = car->road;
    } else {
        const Weather start = startWeather();
        weather_ = weatherNow(start);
        air = start.air();
        road = start.road();
    }
    const SunPlace sun = sunAt(weather_.hour);
    sky_ = {
        .elevation = sun.elevation, .azimuth = sun.azimuth, .cloud = weather_.cloud, .rain = weather_.rain};
    // Each change draws the interface again: whole minutes and degrees
    const double water = weather_.lineWater;
    const ShownDay shown{std::round(weather_.hour * 60.0) / 60.0,
                         std::round(air),
                         std::round(road),
                         water < 0.03   ? "dry"
                         : water < 0.14 ? "damp"
                         : water < 1.1  ? "wet"
                                        : "flooded",
                         weather_.rain > 0.05,
                         weather_.rain > 0.5};
    if (shown == shownDay_)
        return;
    shownDay_ = shown;
    emit conditionsChanged();
}

void SceneControls::setCloudSeed(std::uint32_t seed) {
    cloudSeed_ = seed;
    clouds_.reset();
}

void SceneControls::driftClouds(double seconds) {
    if (!clouds_) {
        constexpr std::uint32_t kSeeds = 1U << 31U;
        const std::uint32_t seed = cloudSeed_.value_or(QRandomGenerator::global()->bounded(kSeeds));
        const WeatherNow start = weatherNow(startWeather());
        clouds_ = ShownClouds{.recipe = pickClouds(seed, start.cloud, start.rain),
                              .drifted = {},
                              .clock = (seed % 10007) * 0.9};
    }
    const std::array<double, 2> speed = cloudDrift(clouds_->recipe, {weather_.wind.x, weather_.wind.z});
    for (std::size_t i = 0; i < speed.size(); i++)
        clouds_->drifted[i] += speed[i] * seconds;
    clouds_->clock += seconds;
}

QString SceneControls::seatName() const {
    return QString::fromUtf8(traitsOf(seat_).name);
}

void SceneControls::setSeatName(const QString& name) {
    const std::optional<Seat> named = drivingViewNamed(name.toStdString());
    if (!named || *named == Seat::Around)
        return;
    // Never kept
    if (*named == Seat::Free) {
        if (seat_ != Seat::Free)
            toggleCamera(Seat::Free);
        return;
    }
    const Seat seat = hasView(*named) ? *named : Seat::Chase;
    // One that a key brought is the player's own only once chosen here
    if (seat == seat_ && !std::exchange(backTo_, std::nullopt))
        return;
    backTo_.reset();
    seat_ = seat;
    emit seatChanged();
    // In a replay it is only for that
    if (rerun_)
        return;
    settings_.camera = seatName().toStdString();
    saveSettings();
}

QStringList SceneControls::views() const {
    QStringList out;
    for (std::size_t i = 0; i < kDrivingViews; i++)
        if (const Seat seat = static_cast<Seat>(i); seat != Seat::Around && hasView(seat))
            out << QString::fromUtf8(traitsOf(seat).name);
    return out;
}

void SceneControls::toggleCamera(Seat seat) {
    if (!live_)
        return;
    if (seat_ == seat) {
        leaveCamera();
        return;
    }
    if (!backTo_)
        backTo_ = seat_;
    else if (*backTo_ == seat)
        backTo_.reset();
    seat_ = seat;
    if (seat == Seat::Free)
        freeCamera_.reset();
    emit seatChanged();
}

void SceneControls::leaveCamera() {
    if (!backTo_)
        return;
    seat_ = *std::exchange(backTo_, std::nullopt);
    emit seatChanged();
}

bool SceneControls::fliesCamera() const {
    return live_ && seat_ == Seat::Free && !livePaused_ && !seatPanel_ && !settingsOpen_ && !replayPicks_ &&
           !show_.films();
}

bool SceneControls::flyKey(const QKeyEvent& press) {
    if (!fliesCamera() || (press.modifiers() & (Qt::ControlModifier | Qt::MetaModifier)))
        return false;
    const std::string code = keyCodeOf(press);
    if (const auto found = keyActions_.find(code);
        found != keyActions_.end() && found->second == KeyAction::FreeCamera) {
        if (!press.isAutoRepeat())
            leaveCamera();
        return true;
    }
    if (code == "KeyR") {
        if (!press.isAutoRepeat())
            freeCamera_.reset();
        return true;
    }
    constexpr double kStep = 2.0;
    if (code == "BracketLeft" || code == "BracketRight") {
        freeCamera_.changeFieldOfView(code == "BracketLeft" ? -kStep : kStep);
        return true;
    }
    // Read each frame while they are down
    constexpr std::array kFly{"KeyW",       "KeyA",      "KeyS",       "KeyD",      "KeyQ",
                              "KeyE",       "Space",     "ArrowUp",    "ArrowDown", "ArrowLeft",
                              "ArrowRight", "ShiftLeft", "ShiftRight", "AltLeft",   "AltRight"};
    // With Alt the others would move the driver's seat
    return std::ranges::find(kFly, code) != kFly.end() || press.modifiers().testFlag(Qt::AltModifier);
}

FreeCamera::Stick SceneControls::flightStick() const {
    FreeCamera::Stick out;
    if (!fliesCamera())
        return out;
    const auto down = [this](auto... codes) { return (keys_.isDown(codes) || ...); };
    const auto way = [](bool more, bool less) { return (more ? 1.0 : 0.0) - (less ? 1.0 : 0.0); };
    out.forwards = way(down("KeyW", "ArrowUp"), down("KeyS", "ArrowDown"));
    out.right = way(down("KeyD", "ArrowRight"), down("KeyA", "ArrowLeft"));
    out.up = way(down("KeyE", "Space"), down("KeyQ"));
    out.fast = down("ShiftLeft", "ShiftRight");
    out.slow = down("AltLeft", "AltRight");
    if (padDrives()) {
        constexpr double kDeadZone = 0.14;
        constexpr double kTrigger = 0.1;
        const auto past = [](double value, double least) { return std::abs(value) > least ? value : 0.0; };
        out.right += past(pad_->leftX, kDeadZone);
        out.forwards -= past(pad_->leftY, kDeadZone);
        out.up += past(pad_->rightTrigger, kTrigger) - past(pad_->leftTrigger, kTrigger);
        // Radians a second at the stick's end
        out.yaw = -past(pad_->rightX, kDeadZone) * 2.0;
        out.pitch = -past(pad_->rightY, kDeadZone) * 1.5;
    }
    for (double* part : {&out.forwards, &out.right, &out.up})
        *part = std::clamp(*part, -1.0, 1.0);
    return out;
}

QVariantMap SceneControls::freeCameraKey() const {
    const DrivingControls::Device device = controls_.drivenWith();
    if (device == DrivingControls::Device::Pad)
        if (const std::optional<int> button = buttonOf(settings_.padButtons, PadAction::FreeCamera))
            return {{"button", *button}};
    if (device == DrivingControls::Device::Wheel)
        if (const auto& bound = settings_.wheel.buttons[static_cast<std::size_t>(PadAction::FreeCamera)];
            bound && bound->button >= 0)
            return {{"control", QStringLiteral("Button %1").arg(bound->button + 1)}};
    const std::vector<std::string>& keys = keysOf(settings_.keys, KeyAction::FreeCamera);
    return keys.empty() ? QVariantMap{} : QVariantMap{{"control", bindings_->nameOf(keys.front())}};
}

void SceneControls::changeSeat() {
    if (backTo_) {
        leaveCamera();
        return;
    }
    // On to the next that this car has
    do
        seat_ = viewAfter(seat_);
    while (!hasView(seat_));
    emit seatChanged();
    // The player's driving view, as the web keeps it; the view around the car is none of the web's
    if (seat_ != Seat::Around && !rerun_) {
        settings_.camera = seatName().toStdString();
        saveSettings();
    }
}

void SceneControls::setStatus(const QString& status) {
    if (status == status_)
        return;
    status_ = status;
    emit statusChanged();
}

void SceneControls::takePictureFrom(double yaw, double pitch, double distance, std::optional<double> metres,
                                    bool braking, double dirt) {
    view_ = {yaw, std::clamp(pitch, kLowest, kHighest), std::clamp(distance, kNearest, kFarthest)};
    setSpinning(false);
    seat_ = Seat::Around;
    still_ = metres;
    picturedBraking_ = braking;
    grime_.dirt = dirt;
    forPictures_ = true;
    emit forPicturesChanged();
}

bool SceneControls::takePictureAt(double seconds, Seat seat) {
    setDriving(true);
    if (!driving_)
        return false;
    seat_ = seat;
    emit seatChanged();
    // A camera that follows the car has its place from the way there
    constexpr double frame = 1.0 / 60.0;
    const std::optional<CarEye> eye = eyeOf(seat);
    for (driven_ = std::max(0.0, seconds - 10.0); driven_ < seconds; driven_ += frame)
        camera_.update(frame, seat, eye ? &*eye : nullptr, drivenPose(), recording_->shape(), {}, {}, {});
    driven_ = std::clamp(seconds, 0.0, recording_->length());
    paused_ = true;
    forPictures_ = true;
    emit forPicturesChanged();
    return true;
}

CarPose SceneControls::drivenPose() const {
    return recording_->at(driven_);
}

void SceneControls::placeCamera(double seconds, const CarPose& car, const CarShape& shape,
                                SceneState& state) {
    const Seat seat = shownSeat();
    const ViewTraits& view = traitsOf(seat);
    const std::optional<std::size_t> other = followedOther();
    const bool closed = other && !sameModel(*other) ? others_.seated(*other).car.glass.windscreen.has_value()
                                                    : cabin_.has_value();
    CameraFeelNow feel;
    DrivingCamera::Road road;
    DrivingCamera::Head head;
    if (live_) {
        const DriveState& now = watchedCar();
        const auto onKerb = [&](Wheel wheel) { return now.surfaces[wheel] == Surface::Kerb; };
        road = {now.travels,
                {onKerb(kLeftFront) || onKerb(kLeftRear), onKerb(kRightFront) || onKerb(kRightRear)},
                std::max(0.0, now.place.forwards) * 3.6,
                track_->project(car.position.x, car.position.z, now.place.s).s};
        if (view.onCar || view.chases)
            feel = cameraFeelNow(settings_.cameraFeel, view.onCar, road.kmh);
        head = {.free = settings_.headMovement == "natural",
                .driving = !waiting(),
                .load = {.forwards = now.place.forwards,
                         .sideways = now.place.sideways,
                         .ahead = track_->sampleAt(now.place.s + Neck::kLooksAhead).position,
                         .offMiddle = now.place.lateral,
                         .upG = now.chassisG,
                         .kmh = road.kmh},
                .helmet = settings_.helmetCamera ? std::optional(settings_.helmetStrength) : std::nullopt,
                .openCockpit = !closed,
                .look = looking()};
    }
    const std::optional<CarEye> eye = eyeOf(seat);
    state.speedBlur = static_cast<float>(feel.blur);
    state.darkening = static_cast<float>(feel.darkening);
    state.exposure = static_cast<float>(cabinExposure(seat, closed));
    if (seat == Seat::Free) {
        // By the clock, even while a replay stands
        if (!freeCamera_.started())
            freeCamera_.update(0.0, car, {}, std::nullopt);
        constexpr double kOverGround = 0.35;
        const Vector3 at = freeCamera_.position();
        GroundHit hit;
        const bool over = groundShown().at({at.x, at.z}, at.y + 4.0, hit);
        const FreeCamera::View seen = freeCamera_.update(
            seconds, car, flightStick(), over ? std::optional(hit.height + kOverGround) : std::nullopt);
        state.camera =
            cameraAt(single(seen.position), single(seen.position + rotated({0.0, 0.0, -1.0}, seen.turn)),
                     {0.0F, 1.0F, 0.0F}, static_cast<float>(seen.fieldOfViewDeg * kPerDegree));
        return;
    }
    const DrivingCamera::View from = camera_.update(state.frozen ? 0.0 : seconds, seat, eye ? &*eye : nullptr,
                                                    car, shape, road, feel, head);
    state.camera = cameraAt(single(from.place.position), single(from.place.position + from.place.looking),
                            single(from.place.up), static_cast<float>(from.fieldOfViewDeg * kPerDegree));
}

/// The boost's key with a latch: on until it is pressed again, the battery is empty, the brake is pressed, or
/// the throttle let go after all of it
bool SceneControls::latchedBoost() {
    if (!boostLatched_)
        return false;
    const DriveState& car = live_->state();
    latchSawFull_ = latchSawFull_ || car.throttle >= 0.9;
    const bool empty = !car.boost || !car.motor || car.motor->charge <= 0.0;
    const bool lifted = car.brake > 0.05 || (latchSawFull_ && car.throttle < 0.5);
    if (empty || (lifted && !car.autopilot))
        boostLatched_ = false;
    return boostLatched_;
}

void SceneControls::steer() {
    const auto now = Clock::now();
    const double seconds = std::chrono::duration<double>(now - steered_).count();
    steered_ = now;
    // In the menus as well, so a button that closes one isn't pressed for the car
    ButtonActions::Frame actions = readActions();
    const bool waited = waiting();
    if (live_)
        workButtons(actions);
    if (!live_)
        return;
    // Each frame, as the car waits without; not while the pause menu has the keys and buttons
    if (!waiting()) {
        if (waited)
            actions.pressed.reset();
        const bool flown = fliesCamera();
        HeldKeys held = keys_.held(keyActions_);
        // W flies the camera and doesn't take the car over from the autopilot
        if (flown)
            held = {.clutch = held.clutch, .gearUp = held.gearUp, .boost = held.boost};
        held.boost = held.boost || latchedBoost();
        DrivingControls::Frame frame = controls_.frame(held, pressed_, {actions, deviceButtons_.lever},
                                                       padDrives() ? pad_ : std::nullopt, wheel_,
                                                       live_->state(), std::min(seconds, kLongestFrame));
        if (flown) {
            frame.input.throttle = frame.input.brake = frame.input.handbrake = 0.0;
            frame.input.steer = frame.input.stick = frame.input.keys = std::nullopt;
            frame.input.steeringWheel = false;
            frame.takesOver = false;
        }
        live_->set(frame.input, frame.rim);
        live_->setTowHeld(towHeld(actions));
        if (frame.takesOver)
            setAutopilot(false);
    }
    pressed_ = {};
    feel();
    const std::optional<std::size_t> other = followedOther();
    const std::size_t as = other ? soundOfOther(*other) : 0;
    clip_.hearAs(as);
    if (!sound_)
        return;
    if (as != heardAs_)
        startSound(as);
    if (!sound_)
        return;
    AudioSettings heard = settings_.audio;
    // The hush of the race's result isn't the replay's
    heard.volume *= rerun_ ? 1.0 : show_.volume();
    sound_->set(soundOf(watchedCar(), traitsOf(shownSeat()).onCar, hushed(), heard));
}

void SceneControls::followSpotter(double now) {
    const AudioSettings& audio = settings_.audio;
    const bool talks = audio.spotter && !waiting() && show_.cars() == nullptr;
    if (!talks) {
        spotter_.reset();
        if (std::exchange(spotterTalks_, false) && sound_)
            sound_->order({});
        return;
    }
    spotterTalks_ = true;
    const DriveState& mine = live_->state();
    std::vector<Vector3>& about = spotterCars_;
    about.clear();
    const std::vector<std::optional<DriveThread::Other>> others = othersNow();
    const std::vector<bool> ghosts = online_ ? online_->ghosts() : std::vector<bool>();
    for (std::size_t i = 0; i < others.size(); i++)
        if (others[i] && !(i < ghosts.size() && ghosts[i]))
            about.push_back(others[i]->state->pose.position);
    if (beside_)
        about.push_back(mine.pose.position + rotated({*beside_, 0.0, 0.0}, mine.pose.orientation));
    const Spotter::Said said =
        spotter_.update(now, mine.pose.position, mine.pose.orientation, mine.place.forwards, about);
    const auto voice = std::ranges::find(kSpotterVoices, audio.spotterVoice);
    SpotterOrder order{
        .call = said.call,
        .voice = voice == kSpotterVoices.end() ? 0 : static_cast<std::size_t>(voice - kSpotterVoices.begin()),
        .volume = audio.spotterVolume,
        .radio = audio.spotterRadio};
    // After its chime
    if (raceModel_.blueCalled()) {
        order.call = SpotterCall::BlueFlag;
        order.delay = 0.4;
    }
    if (order.call)
        spotterSaid_ = order.call;
    if (sound_ && (order.call || said.cut))
        sound_->order(order);
}

void SceneControls::followMusic() {
    // A press moved the show on: its piece goes there with it
    if (const std::optional<double> to = preRace_.takeJump())
        music_.jumpShow(preRace_.musicFrom() + *to);
    MusicInputs in{.replaying = rerun_ != nullptr,
                   .frozen = livePaused_ || seatPanel_,
                   .show = preRace_.playing(),
                   .showFrom = preRace_.musicTime()};
    if (live_) {
        in.phase = MusicInputs::Phase::Driving;
        const DriveState& now = live_->state();
        if (const std::shared_ptr<const RaceState> race = raceNow())
            in.race = race->phase == RaceState::Phase::Lights   ? MusicInputs::Race::Lights
                      : race->phase == RaceState::Phase::Racing ? MusicInputs::Race::Racing
                                                                : MusicInputs::Race::Finished;
        in.speed = now.place.forwards;
        in.load = now.throttle * std::min(1.0, now.engineRpm / data_->gearbox.limiter);
    }
    music_.update(std::chrono::duration<double>(Clock::now().time_since_epoch()).count(), in);
}

bool SceneControls::hushed() const {
    if (rerun_)
        return livePaused_ || clip_.running() || !rerun_->player.sounds();
    // The player's own engine isn't heard where nobody is watched
    return watching_ ? stopped() || !followedOther() : waiting();
}

const HeardCars& SceneControls::hearField(const Camera& camera) {
    const HeardField::Listener by{.camera = camera,
                                  .inside = traitsOf(shownSeat()).onCar,
                                  .plain = picture_.quality == GraphicsChoice::Quality::Low};
    // On the podium they only stand
    if (show_.cars() != nullptr)
        return heardField_.silence(by);
    const std::optional<std::size_t> followed = followedOther();
    // Before the others: what they point to is gone when the drive is next asked for anything
    const DriveState* mine = followed && rerun_ ? &rerun_->car() : nullptr;
    return heardField_.hear(
        othersNow(), [this](std::size_t i) { return soundOfOther(i); }, followed, mine, by,
        std::chrono::duration<double>(since_.time_since_epoch()).count(), !rerun_);
}

void SceneControls::keepClipSound() {
    if (clip_.running())
        clip_.wasDrawn(soundOf(watchedCar(), traitsOf(shownSeat()).onCar, false, settings_.audio),
                       hearField(listener_));
}

namespace {

GrimeSource grimeSource(const DriveState& state) {
    GrimeSource out;
    for (std::size_t i = 0; i < kWheels; i++)
        out.tyres[i] = state.tyres[i].dirt;
    out.speed = state.place.forwards;
    out.mud = state.wetness;
    out.rain = state.weather ? state.weather->rain : 0.0;
    return out;
}

/// The car as it is drawn, for the marks its tyres leave: a little ahead of the last step that was worked out
RoadMarks::Car rollingCar(const DriveState& state, const CarPose& drawn) {
    RoadMarks::Car out;
    const double aheadX = drawn.position.x - state.pose.position.x;
    const double aheadZ = drawn.position.z - state.pose.position.z;
    for (std::size_t i = 0; i < kWheels; i++)
        out.wheels[i] = {state.wheelPlaces[i].x + aheadX, state.wheelPlaces[i].z + aheadZ,
                         markLevel(state.slides[i]), underWheel(state.surfaces[i], state.slides[i].load)};
    out.speed = std::abs(state.place.forwards);
    out.turning = state.place.turning;
    out.brake = state.brake;
    const Vector3 left = rotated({1.0, 0.0, 0.0}, drawn.orientation);
    out.leftX = left.x;
    out.leftZ = left.z;
    return out;
}

} // namespace

void SceneControls::drawWheels(CarPose& car, const CarShape& shape, double seconds, SceneState& state) {
    constexpr double kUsualRadius = 0.33;
    const double forwards = dot(car.velocity, rotated({0.0, 0.0, 1.0}, car.orientation));
    std::array<double, kWheels> rimSpeeds{};
    for (std::size_t i = 0; i < kWheels; i++) {
        WheelPose& wheel = car.wheels[i];
        const double radius = wheels_.tyres()[i] ? wheels_.tyres()[i]->radius : kUsualRadius;
        // A recorded car's wheels all go with it
        rimSpeeds[i] = wheel.stand ? wheel.stand->spinSpeed * radius : forwards;
        wheel.spin = wheelSpin_.next(i, wheel.spin, rimSpeeds[i], radius, seconds);
    }
    state.carShares = wheels_.shares(rimSpeeds);
    TyreSeating::Seated seated = seating_.seat(car, shape.middle, groundShown(), seconds);
    car = seated.car;
    for (std::size_t i = 0; i < kWheels; i++) {
        if (seated.shapes[i]) {
            const TyreSection& tyre = *wheels_.tyres()[i];
            state.carTyres.push_back({tyre.at, *seated.shapes[i],
                                      live_ ? tyreLookOf(shownCar().tyres[i]) : TyreLook{}, tyre.radius,
                                      tyre.halfWidth});
        }
        if (const std::optional<TyrePatch>& patch = seated.patches[i])
            state.tyreFootprints.push_back(
                {single(patch->place),
                 {static_cast<float>(patch->across), static_cast<float>(patch->along)},
                 static_cast<float>(patch->darkness)});
    }
}

SceneState SceneControls::state() {
    SceneState out = drawn();
    if (standIn_ == nullptr || out.car.empty() || picture_.height <= 0.0)
        return out;
    // A sleeve cut open by the edge of the picture would show its inside
    const Camera::Axes& axes = out.camera.axes;
    const auto wide = [](const Vec3& v) { return Vector3{v[0], v[1], v[2]}; };
    const auto [right, up, back] = std::array{wide(axes.right), wide(axes.up), wide(axes.back)};
    const Vector3 at = wide(out.camera.position);
    const Matrix toCamera{right.x, up.x, back.x, 0.0, right.y,         up.y,         back.y,         0.0,
                          right.z, up.z, back.z, 0.0, -dot(right, at), -dot(up, at), -dot(back, at), 1.0};
    const double half = Camera::kNearest * std::tan(out.camera.fieldOfView / 2.0);
    const Vector3 near{half * picture_.width / picture_.height, half, Camera::kNearest};
    for (const StandInDriver::Limb& limb : standIn_->limbs()) {
        Matrix place;
        std::ranges::copy(out.car[limb.node], place.begin());
        if (cutByNearPlane(limb, multiply(toCamera, place), near))
            out.carUnseen.push_back(limb.node);
    }
    return out;
}

SceneState SceneControls::drawn() {
    const auto now = Clock::now();
    const double passed = std::chrono::duration<double>(now - since_).count();
    // A clip's pictures are all as far apart, however long each takes
    const double seconds = clip_.running() ? clip_.step() : passed;
    since_ = now;
    if (spinning_)
        view_.yaw += kSpinPerSecond * seconds;
    view_.yaw = std::remainder(view_.yaw, kTurn);
    if (flying_)
        flown_ = std::fmod(flown_ + kFlightSpeed * seconds, track_->length());
    if (driving_ && !paused_)
        driven_ = std::fmod(driven_ + seconds, recording_->length());

    followReplay(seconds);
    steer();
    followRoom(seconds);
    followLaps();
    const bool driven = driving_ || live_;
    {
        // Live while the player drives; a menu, the pause, a replay or the title screen send one packet at
        // rest
        static const auto start = std::chrono::steady_clock::now();
        const double sinceStart = std::chrono::duration<double, std::milli>(now - start).count();
        udp_.frame(sinceStart, settings_.wheel.telemetryOut, static_cast<int>(settings_.wheel.telemetryPort),
                   {.state = live_ ? &live_->state() : nullptr,
                    .live = live_ && !waiting(),
                    .car = carData(),
                    .track = trackId_,
                    .lapLength = track_ ? track_->length() : 0.0});
    }
    CarPose car = parked_;
    CarShape shape = parkedShape_;
    if (live_) {
        car = live_->pose(now);
        shape = live_->shape();
        readInstruments(live_->state());
        if (qualifying_ && live_->state().race != nullptr)
            raceBegins(*live_->state().race);
        followCareer();
        followPreRace(seconds);
        const double nowMs = std::chrono::duration<double, std::milli>(now.time_since_epoch()).count();
        // Not by the race's own list: each `state()` may be a newer one, in which the race has only just begun
        const RaceDrivers drivers = raceDrivers();
        hud_.setForce(forceReading());
        hud_.gameModel().setDevice(kDeviceNames[static_cast<std::size_t>(controls_.drivenWith())]);
        hud_.setFreeCamera(seat_ == Seat::Free && !rerun_ ? std::optional(freeCameraKey()) : std::nullopt);
        hud_.setTakeOverKey(controls_.onPedals() ? QString() : autopilotKey_);
        followLapClass();
        hud_.setDriving(lapConditions(), kDeviceNames[static_cast<std::size_t>(controls_.drivenWith())],
                        static_cast<double>(QDateTime::currentMSecsSinceEpoch()));
        hud_.update(live_->state(), runId_, nowMs, drivers);
        if (auto lap = hud_.takeLap())
            keepLap(*std::move(lap));
        if (settings_.showFps)
            hud_.countFrame(nowMs);
        else
            hud_.forgetFrames();
        mfd_->update(live_->state(), runId_, nowMs, drivers, hud_.bestLap(), track_->length());
        const auto tone =
            raceModel_.update(live_->state(), launchRevs(data_->launchRevs, data_->gearbox.limiter),
                              settings_, drivers, nowMs, waiting());
        const bool changeUp = shiftBeep_.update(live_->state().gear, js::round(live_->state().engineRpm),
                                                data_->gearbox.limiter, settings_.shiftBeep);
        // The start's ring has its own tones for a rolling start's count and its flag
        const std::optional<RaceCue> asked = hud_.gameModel().cue();
        if (sound_ && (tone || asked || changeUp))
            sound_->play(asked ? *asked : tone.value_or(RaceCue::Shift));
        followSpotter(nowMs / 1000.0);
        if (!waiting())
            resultShown_ = resultsOpen_;
        show_.update(
            RaceShow::Frame{.race = raceNow(),
                            .drivers = drivers,
                            .career = championship(),
                            .round = preRace_.roundLine(),
                            .result = resultShown_ && !rerun_,
                            .preRace = preRace_.playing() || (settings_.preRaceShow && preRace_.wantsGrid()),
                            .seconds = waiting() ? 0.0 : seconds},
            settings_);
        if (!watching_)
            keepRace(raceNow().get());
        takeFitted(live_->state());
        // A wreck starts anew by itself, once: the car says so for a moment longer
        const bool wrecked = live_->state().wrecked;
        if (wrecked && !std::exchange(wreckSeen_, wrecked))
            startRun(true);
        wreckSeen_ = wrecked;
        extraSwitches_.move(live_->state().place.forwards * 3.6);
        garage_->setLive(live_->state());
        if (rerun_)
            car = rerun_->car().pose;
    } else if (driving_) {
        car = drivenPose();
        shape = recording_->shape();
    }
    // Below it is where the model's origin is: its axles are where the car's data says
    shape.middle -= rig_->axlesAhead();
    // The first three stand on the podium, and the player's own car goes on out of sight
    const CarPose onLap = car;
    const Podium* podium = show_.cars();
    if (podium != nullptr) {
        if (const PodiumSet::Slot* slot =
                podium->slotOf(roomRacing() ? OnlineSession::kNumbers - 1 : others_.count())) {
            car = standingCar(*rig_, wheels_, slot->position, slot->turn, groundShown());
            shape.middle = 0.0;
        } else {
            car = outOfSight(car);
        }
    }
    // Who only watches has no car on the road
    if (watching_ && !rerun_)
        car = outOfSight(car);
    if (!live_) {
        raceModel_.clear();
        resultShown_ = false;
        show_.update(std::nullopt, settings_);
        hud_.hide();
        mfd_->hide();
        garage_->setLive(std::nullopt);
    }
    followDay(now);
    SceneState state;
    state.sky = sky_;
    state.water = {weather_.water, weather_.lineWater, weather_.rain};
    state.rubber = weather_.rubber;
    state.wind = {weather_.wind.x, weather_.wind.z};
    state.sprayAhead = live_ ? shownCar().spray : 0.0;
    state.cabin = cabin_;
    state.toCabin = single(inverted(CarRig::axes(car, shape)));
    state.seconds = seconds;
    state.frozen = rerun_ ? livePaused_ || !rerun_->player.playing() : live_ ? stands() : driving_ && paused_;
    driftClouds(state.frozen ? 0.0 : seconds);
    state.clouds = *clouds_;
    state.carPlace = {car.position.x, car.position.y, car.position.z};
    if (live_ && !waiting() && !show_.takesScreen())
        state.rolling = rollingCar(live_->state(), car);
    drawWheels(car, shape, state.frozen ? 0.0 : seconds, state);
    // Those near the one that is watched are drawn whole
    moveOthers(state.frozen ? 0.0 : seconds, followedOther() ? watchedCar().pose : onLap);
    throwUp(state.frozen ? 0.0 : seconds, car, state);
    state.spray = spray_.seen();
    if (live_ && !rerun_ && !watching_ && !preRace_.playing() && !show_.takesScreen()) {
        lineGuide_.advance(state.frozen ? 0.0 : seconds, live_->state(), online_ ? lineSettings() : settings_,
                           hud_.gameModel().wantsCorner());
        hud_.gameModel().setCorner(lineGuide_.corner());
    } else
        lineGuide_.hide();
    state.racingLine = lineGuide_.line();
    state.racingLineOpacity = static_cast<float>(settings_.line.opacity);
    marks_.assign(lineGuide_.pits().begin(), lineGuide_.pits().end());
    if (startLamps_ != nullptr)
        startLamps_->add(marks_, lightsOut());
    judgePosts(state.frozen ? 0.0 : seconds, onLap);
    if (flagPanels_ != nullptr)
        flagPanels_->add(marks_, postFlags_, std::chrono::duration<double>(now.time_since_epoch()).count(),
                         lastEye_);
    state.pitMarks = marks_;
    state.roadEdges = lineGuide_.edges();
    state.crowdFlashes = crowdFlashes_;
    const bool bodyGone = driven && traitsOf(ownSeat()).onCar && !settings_.driverBody;
    if (!state.frozen)
        wiperSwitch_.advance(seconds, weather_.rain, state.sprayAhead);
    std::vector<CarDriver::Posed> figure;
    if (wipers_ != nullptr)
        figure = wipers_->pose(wiperSwitch_.phase());
    const auto joins = [&](const std::vector<CarDriver::Posed>& more) {
        figure.insert(figure.end(), more.begin(), more.end());
    };
    if (rig_->driver()) {
        CarDriver::Frame frame{
            .rimDeg = rig_->rimDegrees(car), .movement = {}, .seconds = state.frozen ? 0.0 : seconds};
        if (live_)
            frame.movement = {shownCar().gear, car.lateralG, car.longitudinalG};
        joins(rig_->driver()->pose(driver_, frame));
        // From the driver's own eye: never the head, and in the views on the car the body as the setting says
        if (driven && shownSeat() == Seat::Cockpit)
            state.carUnseen = rig_->driver()->head();
        if (bodyGone)
            state.carHidden.insert(state.carHidden.end(), rig_->driver()->body().begin(),
                                   rig_->driver()->body().end());
    } else if (standIn_ != nullptr) {
        joins(
            standIn_->pose(standInDrives_, rig_->rimDegrees(car) * kPerDegree, state.frozen ? 0.0 : seconds));
        if (driven && shownSeat() == Seat::Cockpit)
            state.carUnseen = standIn_->head();
        if (bodyGone)
            state.carHidden.insert(state.carHidden.end(), standIn_->body().begin(), standIn_->body().end());
    }
    // Out of the drive nobody is at the pedals
    DashReadings readings;
    readings.car.brake = picturedBraking_ ? 1.0 : 0.0;
    if (live_)
        readings = dashReadingsOf(shownCar(), hud_.deltaS());
    if (podium != nullptr)
        readings.car.throttle = readings.car.brake = readings.car.steering = readings.car.speedKmh = 0.0;
    workLights(now);
    const CarSurroundings around = lampsAround();
    if (extras_ != nullptr)
        joins(extras_->pose(extrasMoved_, readings.car, around, state.frozen ? 0.0 : seconds));
    // After those: what is bent moves on from where they put it
    if (dents_ != nullptr && dents_->any())
        joins(dents_->pose(dented_, readings.car, state.frozen ? 0.0 : seconds, figure));
    state.carGlow = rig_->lamps().glow(lamps_, readings.car, around, seconds);
    if (dash_ != nullptr) {
        CarDash::Frame shown = dash_->update(dashMemory_, readings, around, state.frozen ? 0.0 : seconds);
        state.carGlow.insert(state.carGlow.end(), shown.glow.begin(), shown.glow.end());
        joins(shown.needles);
        std::ranges::move(shown.screens, std::back_inserter(screens_));
    }
    for (const Matrix& node : rig_->pose(car, shape, figure))
        state.car.push_back(single(node));
    const auto [across, along] = contactFootprint(data_ ? data_->model : std::string());
    const Matrix under = rig_->onRoad(car, shape);
    state.carFootprint = Footprint{single(under), {static_cast<float>(across), static_cast<float>(along)}};
    if (!waiting()) {
        GrimeSource met;
        met.rain = weather_.rain;
        grime_ = grimeAfter(grime_, live_ ? grimeSource(live_->state()) : met, seconds);
    }
    state.carGrime = grimeOn(under, grime_, live_ ? shownCar().place.forwards : 0.0);

    // The camera is with the car that is watched
    CarPose watched = watching_ ? onLap : car;
    CarShape watchedShape = shape;
    std::optional<OtherCars::From> from;
    if (const std::optional<std::size_t> other = followedOther()) {
        watched = watchedCar().pose;
        watchedShape = others_.seated(*other).shape;
        state.carPlace = {watched.position.x, watched.position.y, watched.position.z};
        from = {.car = *other,
                .cockpit = shownSeat() == Seat::Cockpit,
                .bodyGone = traitsOf(shownSeat()).onCar && !settings_.driverBody};
    }
    others_.watchFrom(from);
    aimCamera(seconds, watched, watchedShape, state);
    wetGlass(state.frozen ? 0.0 : seconds, watched, watchedShape, state);
    lightLamps(seconds, car, shape, readings.car, around, state);
    nameOthers(onLap, state);
    others_.show(state, state.frozen ? 0.0 : seconds);
    showGhost(state.frozen ? 0.0 : seconds, now, car, state);
    lastEye_ = {state.camera.position[0], state.camera.position[1], state.camera.position[2]};
    giveOff(state.frozen ? 0.0 : seconds, car, shape, readings.car, state);
    placeMirrors(car, shape, std::chrono::duration<double, std::milli>(now.time_since_epoch()).count(),
                 state);
    listener_ = state.camera;
    if (sound_ && !hushed())
        sound_->hear(hearField(listener_), seconds);
    return state;
}

void SceneControls::showGhost(double seconds, Clock::time_point now, const CarPose& car, SceneState& state) {
    // In practice alone
    if (!live_ || rerun_ || race_ || others_.count() > 0 || !settings_.ghost)
        return;
    CarSurroundings lamps;
    lamps.sunElevationDeg = sky_.elevation;
    lamps.rain = sky_.rain;
    ghost_.show(state, live_->lapTime(now), car.position, lamps, seconds);
}

void SceneControls::setPicture(const Picture& picture) {
    using Quality = GraphicsChoice::Quality;
    if (picture.quality != picture_.quality) {
        const bool low = picture.quality == Quality::Low;
        const bool medium = picture.quality == Quality::Medium;
        particles_.set(low      ? CarParticles::Amount::low()
                       : medium ? CarParticles::Amount::medium()
                                : CarParticles::Amount::high());
        spray_.set(low      ? TyreSpray::Amount::low()
                   : medium ? TyreSpray::Amount::medium()
                            : TyreSpray::Amount::high());
        glassWater_.set(low      ? WindscreenWater::Amount::low()
                        : medium ? WindscreenWater::Amount::medium()
                                 : WindscreenWater::Amount::high());
    }
    picture_ = picture;
}

void SceneControls::moveOthers(double seconds, const CarPose& car) {
    if (others_.count() == 0)
        return;
    OtherCars::Player player;
    player.position = car.position;
    player.speed = dot(car.velocity, rotated({0.0, 0.0, 1.0}, car.orientation));
    player.steering = car.steering;
    if (live_) {
        player.throttle = shownCar().throttle;
        player.brake = shownCar().brake;
    }
    CarSurroundings lamps;
    lamps.sunElevationDeg = sky_.elevation;
    lamps.headlights = lights_.on(sky_.elevation, sky_.rain);
    lamps.rain = sky_.rain;
    const double wetness = live_ ? shownCar().wetness : 0.0;
    const Podium* podium = show_.cars();
    if (podium != nullptr)
        player.position = podium->middle();
    // Last: what they point to is gone when the drive is next asked for anything
    std::vector<std::optional<DriveThread::Other>> driven;
    if (live_)
        driven = othersNow();
    others_.setGhosts(online_ && !rerun_ && !watching_ ? online_->ghosts() : std::vector<bool>());
    others_.advance(
        player, driven, podium,
        {.lamps = lamps,
         .wetness = wetness,
         .water = weather_.water,
         .rain = weather_.rain,
         .quality = picture_.quality,
         .most = settings_.mostCars == "auto" ? std::nullopt : std::optional(std::stoi(settings_.mostCars)),
         .camera = lastEye_,
         .now = std::chrono::duration<double>(since_.time_since_epoch()).count()},
        groundShown(), spray_, seconds);
}

std::vector<std::optional<DriveThread::Other>> SceneControls::othersNow() {
    return rerun_ ? rerun_->others() : online_ ? online_->others() : live_->others(since_);
}

void SceneControls::enterRoom(std::unique_ptr<OnlineSession> room) {
    leaveRoom();
    // The computer's cars of the drive so far aren't in the room
    const bool again = live_ && others_.about();
    const bool drivesItself = autopilot();
    if (again)
        setLive(false);
    online_ = std::move(room);
    if (again) {
        setLive(true);
        setAutopilot(drivesItself);
    }
    online_->setDriver(settings_);
    joinRoad();
    // Behind other windows no picture is drawn, and the others would lose this car
    roomTimer_.setInterval(20);
    connect(&roomTimer_, &QTimer::timeout, this, [this] {
        const auto now = Clock::now();
        constexpr auto kNoPicture = std::chrono::milliseconds(100);
        if (!online_ || now - since_ < kNoPicture)
            return;
        followRoom(std::chrono::duration<double>(now - roomSeen_).count());
    });
    roomTimer_.start();
}

void SceneControls::leaveRoom() {
    if (!online_)
        return;
    // Its cars are no longer drawn
    closeReplay();
    roomTimer_.stop();
    disconnect(&roomTimer_, nullptr, this, nullptr);
    endWatching();
    online_.reset();
    roomStart_.reset();
    const bool otherWeather = std::exchange(roomWeather_, std::nullopt).has_value() || hostedWeather_;
    hostedWeather_ = false;
    if (live_)
        live_->setOnline({}, Clock::now());
    if (otherWeather)
        startDay();
    others_.setContent({}, 0, *track_);
    gatherSounds();
}

void SceneControls::joinRoad() {
    if (!online_)
        return;
    trackAsked_.clear();
    onlineTheirs_.clear();
    if (!data_) {
        online_->setRoad(std::nullopt);
        return;
    }
    const ContentCar* listed = game_ ? game_->car(carId_) : nullptr;
    std::size_t skin = 0;
    if (listed != nullptr)
        if (const ManifestSkin* worn = wornSkin(*listed, settings_.carSkins))
            skin = static_cast<std::size_t>(worn - listed->skins.data());
    online_->setRoad(
        OnlineSession::Driven{.track = *track_,
                              .car = *data_,
                              .trackId = trackId_,
                              .carId = carId_,
                              .skin = skin,
                              .skins = listed != nullptr ? std::max<std::size_t>(listed->skins.size(), 1) : 1,
                              .pitLane = track_->data().pitLane.has_value()});
}

std::vector<net::SharedRoad::Look> SceneControls::onlineLooks() const {
    std::vector<net::SharedRoad::Look> out;
    if (online_ && online_->road() != nullptr)
        for (const net::SharedRoad::Seat& seat : online_->road()->seats())
            out.push_back(seat.look);
    return out;
}

void SceneControls::setOnlineCars(std::vector<OtherCars::Kind> kinds,
                                  const std::vector<OtherCars::Worn>& cars, std::vector<bool> theirs) {
    others_.setContent(std::move(kinds), cars, *track_);
    onlineTheirs_ = std::move(theirs);
    const std::size_t before = sounds_.size();
    gatherSounds();
    // It knows only the sounds it began with
    if (live_ && sound_ && sounds_.size() != before)
        startSound(heardAs_);
}

void SceneControls::followRoom(double seconds) {
    if (!online_)
        return;
    const auto now = Clock::now();
    roomSeen_ = now;
    online_->setDriver(settings_);
    std::optional<OnlineSession::Own> own;
    if (live_)
        own.emplace(OnlineSession::Own{.car = live_->state(),
                                       .pose = {},
                                       .seconds = seconds,
                                       .parked = waiting(),
                                       .autopilot = autopilot_,
                                       .computers = {}});
    if (own) {
        own->pose = live_->pose(now);
        own->computers = live_->computers(now);
    }
    online_->advance(
        now, own,
        [this](std::size_t seat) -> std::optional<net::SharedRoad::Built> {
            if (seat >= others_.count() || seat >= onlineTheirs_.size())
                return std::nullopt;
            const std::optional<CarData>& data = others_.seated(seat).car.data;
            return net::SharedRoad::Built{others_.model(seat),
                                          onlineTheirs_[seat] && data ? &*data : nullptr};
        },
        groundShown());
    if (live_ && online_->road() != nullptr)
        live_->setOnline(online_->road()->forDrive(), now);
    shareWeather(now);
    room_->follow(now);
    if (room_->over()) {
        leaveRoom();
        room_->ended();
        return;
    }
    goToRoomsTrack();
    takeRoomOrders();
    followWatching();
    if (!live_)
        return;
    if (const std::optional<OnlineSession::ForDrive> race = online_->raceForDrive())
        live_->setOwnRace(race->now, race->lights, race->starts);
    // The computer's drivers don't drive in it: their laps come from one of this car's
    if (!online_->desk().wantsUsualLap())
        usualLapAsked_ = false;
    else if (!std::exchange(usualLapAsked_, true) && !live_->state().usualLap)
        live_->measureUsualLap();
    const std::optional<QualifyingReading> qualifies = online_->desk().qualifying();
    if (qualifies || roomQualifies_)
        live_->setQualifying(qualifies);
    if (std::exchange(roomQualifies_, qualifies.has_value()) != roomQualifies_)
        emit menuItemsChanged();
}

std::optional<int> SceneControls::lightsOut() const {
    if (!watching_)
        return raceModel_.phase() == QLatin1String("lights") ? std::optional(raceModel_.lights())
                                                             : std::nullopt;
    const std::shared_ptr<const RaceState>& race = online_->desk().state();
    return race != nullptr && race->phase == RaceState::Phase::Lights ? std::optional(race->lights)
                                                                      : std::nullopt;
}

void SceneControls::followWatching() {
    // A race in which this player has no car is theirs to see: once, as they may leave it for the title
    // screen
    const net::RoomRace* const race = online_->desk().race();
    if (race != nullptr && race->watches() && watchedRace_ != race->start().id && title_ && !driveWaits_ &&
        !loading_) {
        watchedRace_ = race->start().id;
        if (!live_)
            drive();
    }
    const bool watches = live_ && online_->watches();
    if (!watches) {
        endWatching();
        return;
    }
    if (!std::exchange(watching_, true)) {
        watchedBefore_.reset();
        closeSeatPanel();
        live_->setPaused(waiting());
        cutReplay();
        emit watchingChanged();
        emit menuItemsChanged();
    }
    if (const std::optional<std::size_t> now = online_->watched(); now != watchedBefore_) {
        watchedBefore_ = now;
        cutReplay();
    }
    watch_.update(online_.get(), Clock::now());
}

void SceneControls::endWatching() {
    if (!std::exchange(watching_, false))
        return;
    watch_.update(nullptr, Clock::now());
    if (live_) {
        live_->setPaused(waiting());
        cutReplay();
    }
    emit watchingChanged();
    emit menuItemsChanged();
}

void SceneControls::watchDriver(const QString& peer) {
    if (watching_)
        online_->focus().pick(peer.isEmpty() ? std::nullopt : std::optional(peer.toStdString()));
}

void SceneControls::watchNext(int places) {
    if (watching_)
        online_->focus().step(places);
}

void SceneControls::openRoomPage() {
    setPaused(true);
    emit multiplayerAsked();
}

bool SceneControls::watchKey(const QKeyEvent& press) {
    if (!watching_ || stopped() || settingsOpen_ || fliesCamera() ||
        (press.modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)))
        return false;
    switch (press.key()) {
    case Qt::Key_Left:
    case Qt::Key_Up:
    case Qt::Key_Backtab:
        watchNext(-1);
        return true;
    case Qt::Key_Right:
    case Qt::Key_Down:
    case Qt::Key_Tab:
        watchNext(press.modifiers().testFlag(Qt::ShiftModifier) ? -1 : 1);
        return true;
    case Qt::Key_Space:
        if (!press.isAutoRepeat())
            watchDriver({});
        return true;
    default:
        return false;
    }
}

void SceneControls::shareWeather(Clock::time_point now) {
    net::Room& room = online_->room();
    if (!room.lobby())
        return;
    if (room.isHost()) {
        const net::RoomSettings& chosen = room.settings();
        hostedWeather_ = chosen.weather || chosen.timeOfDay || chosen.timePace;
        // The lobby is told every other second
        if (now - weatherTold_ < std::chrono::milliseconds(500))
            return;
        weatherTold_ = now;
        std::optional<Weather::Told> told;
        if (live_) {
            live_->ask([slot = toldWeather_](DrivenCar& car) {
                if (!car.weather())
                    return;
                Weather::Told is = car.weather()->told();
                const std::scoped_lock lock(slot->guard);
                slot->last = std::move(is);
            });
            const std::scoped_lock lock(toldWeather_->guard);
            told = std::exchange(toldWeather_->last, std::nullopt);
        } else {
            told = startWeather().told();
        }
        if (told)
            room.setWeather(net::roomWeather(*told));
        return;
    }
    const std::optional<net::RoomWeather>& said = room.lobby()->weather;
    if (!said || (roomWeather_ && now - weatherTold_ < std::chrono::milliseconds(1500)))
        return;
    Weather::Told told = net::weatherOf(*said);
    // The same lobby again
    if (roomWeather_ && told.passed == roomWeather_->passed && told.start == roomWeather_->start)
        return;
    weatherTold_ = now;
    const bool other = !roomWeather_ || roomWeather_->start != told.start;
    roomWeather_ = std::move(told);
    if (live_)
        live_->ask([is = *roomWeather_](DrivenCar& car) {
            if (car.weather())
                car.weather()->hear(is);
        });
    if (other) {
        newSky();
        emit conditionsChanged();
    }
}

PlayerSettings SceneControls::lineSettings() const {
    const net::Room& room = online_->room();
    if (!room.lobby())
        return settings_;
    const std::optional<net::RoomRules>& rules =
        room.race() && room.race()->rules ? room.race()->rules : room.lobbySettings().rules;
    PlayerSettings out = settings_;
    switch (rules ? rules->racingLine.value_or(net::LineRule::Player) : net::LineRule::Player) {
    case net::LineRule::Off:
        out.racingLine = false;
        // Braking's colour on it would be the line
        out.line.edgeColour = "white";
        break;
    case net::LineRule::Zones:
        out.racingLine = true;
        out.line.shows = "zones";
        break;
    case net::LineRule::Player:
        break;
    }
    return out;
}

void SceneControls::goToRoomsTrack() {
    const std::optional<std::string>& wanted = online_->wantedTrack();
    if (!wanted || loading_ || !room_->hasTrack(online_->room().lobbySettings()) || wanted == trackAsked_)
        return;
    trackAsked_ = *wanted;
    if (live_)
        toTitle();
    chooseCircuit(QString::fromStdString(*wanted));
}

void SceneControls::makeUpName() {
    if (!settingsFile_ || !settingsFile_->nameless())
        return;
    makeUpDriver(settings_, [] { return QRandomGenerator::global()->generateDouble(); });
    saveSettings();
    emit settingsChanged();
}

void SceneControls::takeRoomOrders() {
    for (const net::RaceDesk::Order& order : online_->desk().orders()) {
        if (const auto* begins = std::get_if<net::RaceDesk::Begins>(&order)) {
            roomStart_ = *begins;
        } else if (std::holds_alternative<net::RaceDesk::ToPits>(order)) {
            if (live_)
                live_->sendToBox();
        } else if (std::holds_alternative<net::RaceDesk::Leaves>(order)) {
            roomStart_.reset();
            if (!live_)
                continue;
            live_->endOwnRace();
            startRun(false);
            emit liveChanged();
        } else if (live_) {
            startRun(true);
            if (roomPilot_)
                setAutopilot(true);
        } else if (title_) {
            drive();
        }
    }
    if (!roomStart_)
        return;
    // From a menu too: everybody else is on the grid
    if (!live_ && title_ && !driveWaits_)
        drive();
    if (live_)
        startRoomRace(*std::exchange(roomStart_, std::nullopt));
}

void SceneControls::startRoomRace(const net::RaceDesk::Begins& begins) {
    newRun();
    const net::RoomRules& rules = begins.rules;
    std::shared_ptr<OwnRace::Start::Computers> computers;
    if (begins.computers) {
        const net::RaceDesk::Begins::Computers& they = *begins.computers;
        const bool truce = they.collisions == net::Collisions::GhostFirstLap ||
                           they.collisions == net::Collisions::Protected;
        computers = std::make_shared<OwnRace::Start::Computers>(
            OwnRace::Start::Computers{.start = {.seed = QRandomGenerator::global()->generate(),
                                                .standing = !begins.rolling,
                                                .places = they.places,
                                                .slot = begins.slot,
                                                .cars = begins.cars,
                                                .skill = they.skill,
                                                .damage = damageLevelNamed(rules.damage),
                                                .touch = they.collisions != net::Collisions::Off,
                                                .truce = truce,
                                                .laps = they.laps,
                                                .minutes = they.minutes,
                                                .stops = they.stops},
                                      .car = *data_});
    }
    live_->startOwnRace({.run = begins.run,
                         .slot = begins.slot,
                         .cars = begins.cars,
                         .rolling = begins.rolling,
                         .byHand = !begins.rolling && !settings_.autoGearbox &&
                                   begins.manualStart.value_or(settings_.race.launch == "manual"),
                         .penalties = rules.penalties,
                         .stops = begins.stops,
                         .limits = limitsRules(carClass_, rules.preset,
                                               rules.trackLimits && rules.penalties ? "auto" : "off"),
                         .damage = damageLevelNamed(rules.damage),
                         .backAt = begins.backAt,
                         .computers = std::move(computers),
                         .outside = begins.outside});
    if (!roomPilot_)
        autopilot_ = false;
    live_->ask([drives = autopilot_](DrivenCar& car) { car.autopilotDrives = drives; });
    emit autopilotChanged();
    setPaused(false);
    // The menu is a race's now
    emit liveChanged();
}

void SceneControls::leaveRoomRace() {
    if (roomRacing())
        online_->desk().leave();
    setPaused(false);
}

void SceneControls::raceInRoom(std::size_t players, int laps, bool rolling, int qualifying, int computers) {
    if (!online_)
        return;
    roomPilot_ = autopilot_;
    if (players == 0)
        return;
    net::RoomSettings settings = online_->room().settings();
    settings.track = trackId_;
    settings.laps = laps;
    settings.start = rolling ? net::StartKind::Rolling : net::StartKind::Standing;
    if (qualifying > 0)
        settings.qualifyingMinutes = qualifying;
    if (computers > 0)
        settings.computerDrivers = computers;
    online_->raceBetween(players, std::move(settings));
}

void SceneControls::judgePosts(double seconds, const CarPose& car) {
    const double now = std::chrono::duration<double>(since_.time_since_epoch()).count();
    // It must last as long as its order is looked at
    const std::shared_ptr<const RaceState> state = live_ ? shownCar().race : nullptr;
    if (state == nullptr) {
        PostFlags::Race none;
        none.s = live_ ? shownCar().place.s : track_->project(lastEye_.x, lastEye_.z).s;
        // A picture stands still
        postFlags_.update(shownFlag_ ? 1.0 : seconds, now, none, *track_);
        return;
    }
    const DriveState& mine = live_->state();
    PostFlags::Race race;
    race.racing = state->phase == RaceState::Phase::Racing;
    race.safetyCar = state->safetyCar.has_value();
    race.blue = state->blue.has_value();
    race.s = mine.place.s;
    std::vector<PostFlags::Car> cars{{.id = 0,
                                      .place = car.position,
                                      .velocity = car.velocity,
                                      .s = mine.place.s,
                                      .racing = race.racing}};
    const std::vector<std::optional<DriveThread::Other>> others = othersNow();
    for (std::size_t i = 0; i < others.size(); i++)
        if (others[i])
            cars.push_back({.id = i + 1,
                            .place = others[i]->pose.position,
                            .velocity = others[i]->pose.velocity,
                            .s = others[i]->state->place.s,
                            .racing = std::ranges::none_of(state->order, [&](const RaceState::Standing& it) {
                                return it.car == i && it.finished;
                            })});
    race.cars = cars;
    postFlags_.update(seconds, now, race, *track_);
}

void SceneControls::throwUp(double seconds, const CarPose& car, SceneState& state) {
    state.particles = &particles_;
    // In a pause it all hangs in the air
    if (state.frozen)
        return;
    const TyreSpray::Air air{weather_.water, weather_.wind.x, weather_.wind.z};
    // Nor of one that stands on the podium, or in a replay, which knows nothing of its tyres
    if (!live_ || rerun_ || show_.cars() != nullptr) {
        particles_.advance(seconds, nullptr);
        spray_.advance(seconds, nullptr, air);
        return;
    }
    const DriveState& now = live_->state();
    // Drawn a little ahead of the last step that was worked out
    const Vector3 ahead = car.position - now.pose.position;
    CarParticles::Car from;
    for (std::size_t i = 0; i < kWheels; i++) {
        const Vector3 at = now.wheelPlaces[i] + ahead;
        from.wheels[i] = {.at = at,
                          .ground = car.wheels[i].road.value_or(car.position.y),
                          .slide = now.slides[i],
                          .surface = now.surfaces[i],
                          .spin = now.wheelSpeeds[i]};
    }
    from.left = rotated({1.0, 0.0, 0.0}, car.orientation);
    from.ahead = rotated({0.0, 0.0, 1.0}, car.orientation);
    from.speed = now.place.forwards;
    particles_.advance(seconds, &from, now.wetness);

    TyreSpray::Car wet;
    int onRoad = 0;
    for (std::size_t i = 0; i < kWheels; i++) {
        const CarParticles::Wheel& wheel = from.wheels[i];
        wet.tyres[i] = {wheel.at.x, wheel.ground, wheel.at.z};
        onRoad += wheel.slide.load > kPresses && wheel.surface != Surface::Grass &&
                  wheel.surface != Surface::Gravel;
    }
    wet.ahead = from.ahead;
    wet.speed = from.speed;
    wet.wetness = now.wetness;
    wet.lamps = (lights_.on(sky_.elevation, sky_.rain) ? 1.0 : 0.3) + (now.brake > kBraking ? 0.7 : 0.0);
    wet.onRoad = onRoad / 4.0;
    spray_.advance(seconds, onRoad > 0 ? &wet : nullptr, air);
}

void SceneControls::giveOff(double seconds, const CarPose& car, const CarShape& shape,
                            const CarReadings& readings, SceneState& state) {
    if (!live_ || !fumes_.any() || show_.cars() != nullptr)
        return;
    fumes_.advance(seconds, readings);
    state.fumes = &fumes_;
    state.fumesBody = single(rig_->body(car, shape));
}

void SceneControls::workLights(Clock::time_point now) {
    const double nowMs = std::chrono::duration<double, std::milli>(now.time_since_epoch()).count();
    const bool driven = live_ && !waiting() && !settingsOpen_;
    const HeadlightButton::Step button =
        lightsButton_.update(has(actionsHeld_, PadAction::Headlights), nowMs, driven);
    if (button.switches)
        lights_.turn(sky_.elevation, sky_.rain);
    const bool held = keys_.flash(keyActions_) || has(actionsHeld_, PadAction::HeadlightFlash);
    flashing_ =
        flash_.update(held || button.flash, nowMs, driven && headlamps_ != nullptr && headlamps_->any());
}

CarSurroundings SceneControls::lampsAround() const {
    CarSurroundings out;
    out.sunElevationDeg = sky_.elevation;
    // On the title screen the car stands with its lamps lit
    out.headlights = titled() || lights_.on(sky_.elevation, sky_.rain);
    out.highBeam = flashing_;
    out.rain = sky_.rain;
    // A replay keeps nothing of these
    if (rerun_) {
        out.switches = extraSwitches_.on();
        return out;
    }
    out.pitLimiter = live_ && live_->state().pit && live_->state().pit->limiter;
    if (live_ && live_->state().race != nullptr) {
        using Flag = CarSurroundings::Flag;
        const RaceState& race = *live_->state().race;
        out.flag = race.yellow == Yellow::Double                       ? Flag::DoubleYellow
                   : race.yellow == Yellow::Single || race.safetyCar ? Flag::Yellow
                   : race.blue                                       ? Flag::Blue
                                                                     : Flag::None;
        out.place = race.position;
    }
    out.switches = extraSwitches_.on();
    return out;
}

void SceneControls::lightLamps(double seconds, const CarPose& car, const CarShape& shape,
                               const CarReadings& readings, const CarSurroundings& around,
                               SceneState& state) {
    if (headlamps_ == nullptr)
        return;
    const bool on = lights_.on(sky_.elevation, sky_.rain);
    if (headlightsShown_ != (on || flashing_) || flashShown_ != flashing_) {
        headlightsShown_ = on || flashing_;
        flashShown_ = flashing_;
        emit headlightsChanged();
    }
    const Headlamps::Beam beam = headlamps_->beam(on, flashing_);
    const std::vector<PartGlow> glass = headlamps_->glass(beam, titled());
    state.carGlow.insert(state.carGlow.end(), glass.begin(), glass.end());
    const Matrix axes = CarRig::axes(car, shape);
    state.headlamps = headlamps_->spots(beam, axes, picture_.quality == GraphicsChoice::Quality::High);
    if (WetRoad(state.water).mirrorsLamps()) {
        state.roadLamps = headlamps_->roadLamps(on, readings.brake > kBraking, axes);
    }
    // It lights the wet road, and the falling rain
    if (const auto lit = headlamps_->roadBeam(beam, axes))
        state.roadBeams.push_back(*lit);
    state.ownBeams = state.roadBeams.size();
    const Vec3& eye = state.camera.position;
    state.flares = headlamps_->flares(beam, on, readings.brake > kBraking, axes, {eye[0], eye[1], eye[2]},
                                      (driving_ || live_) && traitsOf(ownSeat()).onCar);
    if (!titled()) {
        const std::vector<LampFlare> others =
            rig_->lamps().flares(lamps_, readings, around, rig_->body(car, shape), seconds);
        state.flares.insert(state.flares.end(), others.begin(), others.end());
    }
}

void SceneControls::aimCamera(double seconds, const CarPose& car, const CarShape& shape, SceneState& state) {
    if (titled()) {
        const double wheelbase = data_ ? data_->chassis.wheelbase : kUsualWheelbase;
        const TitleCamera::View view =
            titleCamera_.update(seconds, car, wheelbase, picture_.width, picture_.height);
        state.camera = cameraAt(single(view.position), single(view.lookAt), single(view.up),
                                static_cast<float>(view.fieldOfViewDeg * kPerDegree));
        state.camera.shiftX = static_cast<float>(view.frameX);
        return;
    }
    if (preRace_.playing()) {
        aimPreRace(car, shape, state);
        return;
    }
    if (show_.films()) {
        const ShowView view =
            show_.view(column(CarRig::axes(car, shape), 3), car.orientation,
                       picture_.width / std::max(picture_.height, 1.0), skyLight(sky_).light.haze[3]);
        state.camera = cameraAt(single(view.position), single(view.lookAt), {0.0F, 1.0F, 0.0F},
                                static_cast<float>(view.fieldOfViewDeg * kPerDegree));
        // What the car reflects is round it, or round what is looked at
        if (show_.takesScreen())
            state.carPlace = {view.lookAt.x, view.lookAt.y, view.lookAt.z};
        filmed_ = true;
        return;
    }
    // Back in the driver's seat at once, not on the way there
    if (std::exchange(filmed_, false))
        camera_.reset();
    if ((driving_ || live_) && seat_ != Seat::Around) {
        placeCamera(seconds, car, shape, state);
        return;
    }
    const bool road = flying_ || still_;
    const Subject subject =
        road ? roadAt(still_.value_or(flown_))
             : Subject{single(car.position), headingOf(rotated({0.0, 0.0, 1.0}, car.orientation))};
    OrbitCamera camera;
    camera.target = subject.at;
    camera.target[1] += road ? kOverRoad : kCarMiddle;
    camera.yaw = static_cast<float>(std::remainder(subject.heading + view_.yaw, kTurn));
    camera.pitch = static_cast<float>(view_.pitch);
    camera.distance = static_cast<float>(view_.distance);
    state.camera = camera.camera();
}

void SceneControls::wetGlass(double seconds, const CarPose& car, const CarShape& shape, SceneState& state) {
    using On = WindscreenWater::On;
    WindscreenWater::Frame frame;
    const std::optional<std::size_t> other = followedOther();
    // Another model's glass isn't known here
    if ((driving_ || live_) && !titled() && shownSeat() == Seat::Cockpit && (!other || sameModel(*other)))
        frame.on = cabin_ ? On::Windscreen : On::Visor;
    frame.seconds = seconds;
    frame.rain = weather_.rain;
    frame.spray = state.sprayAhead;
    frame.wiperPhase = wiperSwitch_.phase();
    frame.body = watchedRig().body(car, shape);
    frame.aspect = picture_.width / std::max(picture_.height, 1.0);
    glassWater_.advance(frame);
    if (frame.on == On::Windscreen && !other && glass_ != nullptr && glass_->windscreen)
        state.carGrime.dry = dryCabin(*glass_->windscreen, frame.body);
    state.glassWater = &glassWater_;
    state.glassBody = single(frame.body);
}

void SceneControls::nameOthers(const CarPose& car, const SceneState& state) {
    HudModel::About about;
    const RaceState* race = live_ ? live_->state().race.get() : nullptr;
    // Nobody is named on the podium
    if (live_ && !rerun_ && !preRace_.playing() && show_.cars() == nullptr) {
        const auto wide = [](const Vec3& v) { return Vector3{v[0], v[1], v[2]}; };
        for (const OtherCars::Seen& other : others_.seen())
            about.cars.push_back({.car = other.car,
                                  .place = other.pose->position,
                                  .turn = other.pose->orientation,
                                  .drawn = other.drawn});
        about.place = car.position;
        about.turn = car.orientation;
        const Camera& camera = state.camera;
        about.view = {.eye = wide(camera.position),
                      .right = wide(camera.axes.right),
                      .up = wide(camera.axes.up),
                      .ahead = wide(camera.axes.back) * -1.0,
                      .tangent = std::tan(static_cast<double>(camera.fieldOfView) / 2.0),
                      .width = picture_.width,
                      .height = picture_.height,
                      .shiftX = camera.shiftX,
                      .shiftY = camera.shiftY};
        about.radar = settings_.radar && (race == nullptr || race->phase != RaceState::Phase::Lights);
        about.names = settings_.carNames && picture_.width > 0.0 && picture_.height > 0.0;
    }
    std::vector<int> connections;
    if (roomRacing()) {
        const std::vector<net::RoomRace::Driver> drivers = online_->desk().race()->drivers();
        const std::vector<std::size_t> numbers = online_->numbers();
        connections.assign(OnlineSession::kNumbers, -1);
        for (std::size_t i = 1; i < drivers.size(); i++)
            if (!net::isComputerId(drivers[i].peer))
                connections[numbers[i]] = room_->steps(drivers[i].peer).value_or(0);
    }
    hud_.gameModel().setConnections(std::move(connections));
    hud_.setAbout(about, race, raceDrivers());
}

void SceneControls::placeMirrors(const CarPose& car, const CarShape& shape, double nowMs, SceneState& state) {
    const bool driven = driving_ || live_;
    const ViewTraits& view = traitsOf(driven ? ownSeat() : Seat::Around);
    // The driver's own; from behind the car they are small, and only worth it on High
    const bool wanted = mirrors_ != nullptr && !preRace_.playing() && mirrors_->live() && view.seesMirrors &&
                        !titled() && (!view.chases || picture_.quality == GraphicsChoice::Quality::High);
    const Matrix body = rig_->body(car, shape);
    const auto wide = [](const Vec3& v) { return Vector3{v[0], v[1], v[2]}; };
    const Camera& camera = state.camera;
    const Onlooker from{wide(camera.position), wide(camera.axes.right),
                        wide(camera.axes.up),  wide(camera.axes.back),
                        camera.fieldOfView,    picture_.width / std::max(picture_.height, 1.0),
                        picture_.height,       Camera::kNearest};
    const bool framed = seenMirrors_.update(wanted && mirrors_->inView(body, from, true), nowMs);
    // The web's `carMirrorsOn`, for the quality the scene is shown in
    const bool on = settings_.carMirrors.value_or(picture_.quality != GraphicsChoice::Quality::Low);
    if (on && wanted && mirrors_->inView(body, from, false)) {
        state.mirrors.body = single(body);
        for (const PartPlace& part : mirrors_->parts())
            state.carShares.push_back({part, 0.0});
    } else if (!on && mirrors_ != nullptr && driven && view.facesMirrors) {
        state.carMaterials.assign(mirrors_->dark().begin(), mirrors_->dark().end());
    }

    const std::optional<hud::MirrorPlace> place = hud::mirrorPlace(picture_.width);
    const hud::MirrorChoice choice = settings_.virtualMirror == "always" ? hud::MirrorChoice::Always
                                     : settings_.virtualMirror == "off"  ? hud::MirrorChoice::Off
                                                                         : hud::MirrorChoice::Auto;
    const bool shown = driven && place && !rerun_ && !show_.films() && !preRace_.playing() &&
                       hud::mirrorWanted({.view = view.hudMirror,
                                          .choice = choice,
                                          .carMirrorsCoverSides = framed && mirrors_->coverSides(),
                                          .othersAbout = others_.about()});
    if (shown) {
        const auto pixels = [&](double units) { return static_cast<float>(units * picture_.pixelRatio); };
        state.mirrors.strip = {single(CarRig::axes(car, shape)),
                               {pixels(place->x), pixels(place->y), pixels(place->width),
                                pixels(place->height), pixels(1.0), static_cast<float>(hud::kMirrorCorners)}};
    }
    const QRectF now = shown ? QRectF(place->x, place->y, place->width, place->height) : QRectF();
    if (now != mirrorPlace_) {
        mirrorPlace_ = now;
        emit mirrorPlaceChanged();
    }
}

void SceneControls::handle(QEvent* event) {
    const auto turn = [this](double yaw, double pitch) {
        view_.yaw += yaw;
        view_.pitch = std::clamp(view_.pitch + pitch, kLowest, kHighest);
    };
    switch (event->type()) {
    case QEvent::MouseButtonPress:
    case QEvent::MouseButtonDblClick:
        dragging_ = true;
        dragFrom_ = static_cast<QMouseEvent*>(event)->position();
        break;
    case QEvent::MouseMove:
        if (dragging_) {
            const QPointF at = static_cast<QMouseEvent*>(event)->position();
            constexpr double kFlown = 0.0042;
            if (fliesCamera())
                freeCamera_.look((dragFrom_.x() - at.x()) * kFlown, (dragFrom_.y() - at.y()) * kFlown);
            else // The car follows the mouse, so the camera goes the other way
                turn((dragFrom_.x() - at.x()) * kPerPixel, (at.y() - dragFrom_.y()) * kPerPixel);
            dragFrom_ = at;
        }
        break;
    case QEvent::MouseButtonRelease:
        dragging_ = false;
        break;
    case QEvent::Wheel: {
        const auto* wheel = static_cast<QWheelEvent*>(event);
        if (fliesCamera()) {
            // With Alt some systems turn it sideways
            const QPoint by = wheel->angleDelta();
            const double turned = (by.y() != 0 ? by.y() : by.x()) / kWheelClick;
            if (turned == 0.0)
                break;
            const double much = std::min(1.5, std::abs(turned));
            const double towards = turned < 0.0 ? 1.0 : -1.0;
            if (wheel->modifiers().testFlag(Qt::AltModifier))
                freeCamera_.changeFieldOfView(towards * 2.0 * std::max(0.25, much));
            else
                freeCamera_.changeSpeed(std::pow(1.18, -towards * std::max(0.2, much)));
            break;
        }
        const double clicks = wheel->angleDelta().y() / kWheelClick;
        view_.distance = std::clamp(view_.distance * std::pow(kZoom, -clicks), kNearest, kFarthest);
        break;
    }
    case QEvent::KeyRelease: {
        const auto* key = static_cast<QKeyEvent*>(event);
        if (key->isAutoRepeat())
            break;
        const auto found = keyActions_.find(keyCodeOf(*key));
        if (cameraKeyDown_ && found != keyActions_.end() && found->second == KeyAction::Camera) {
            cameraKeyDown_.reset();
            changeSeat();
        }
        break;
    }
    case QEvent::FocusOut:
        // Their release goes to another window
        keys_.clear();
        cameraKeyDown_.reset();
        break;
    case QEvent::KeyPress: {
        const auto* press = static_cast<QKeyEvent*>(event);
        if (press->key() == Qt::Key_Q && press->modifiers().testFlag(Qt::ControlModifier)) {
            quit();
            break;
        }
        // The title screen's keys are its own, and the Settings screen's; the scene behind is only to look at
        if ((title_ && !live_) || settingsOpen_)
            break;
        // Before a round Enter starts, and the space bar goes on
        if (preRaceOn() && press->key() != Qt::Key_Escape) {
            const int key = press->key();
            const Qt::KeyboardModifiers held = press->modifiers();
            if (press->isAutoRepeat() ||
                held.testAnyFlags(Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier))
                break;
            if (key == Qt::Key_Return || key == Qt::Key_Enter)
                preRace_.start();
            else if (key == Qt::Key_Space || key == Qt::Key_Backspace)
                preRace_.press(std::chrono::duration<double>(Clock::now().time_since_epoch()).count());
            break;
        }
        // Any key goes on from the podium, and does nothing else
        if (show_.takesScreen() && !waiting()) {
            if (!press->isAutoRepeat())
                show_.skip();
            break;
        }
        if (seatPanelKey(*press) || seatKeys(*press))
            break;
        if (live_ && menuKey(*press))
            break;
        if (mfdKey(*press))
            break;
        if (press->isAutoRepeat() && live_)
            break;
        if (press->key() == Qt::Key_Escape && live() && hud_.lapOpen()) {
            hud_.setLapOpen(false);
            break;
        }
        if (press->key() == Qt::Key_Escape) {
            setPaused(true);
            break;
        }
        // With nobody at the wheel the arrows turn the camera
        if (!live_) {
            switch (press->key()) {
            case Qt::Key_Left:
                turn(-kPerKey, 0.0);
                return;
            case Qt::Key_Right:
                turn(kPerKey, 0.0);
                return;
            case Qt::Key_Up:
                turn(0.0, kPerKey);
                return;
            case Qt::Key_Down:
                turn(0.0, -kPerKey);
                return;
            default:
                break;
            }
        }
        if (const auto found = keyActions_.find(keyCodeOf(*press)); found != keyActions_.end())
            act(found->second);
        break;
    }
    default:
        break;
    }
}

void SceneControls::act(KeyAction action) {
    // The car's keys do nothing in a replay
    if (rerun_) {
        constexpr std::array kThere{KeyAction::Camera,     KeyAction::Replay,   KeyAction::Mute,
                                    KeyAction::Headlights, KeyAction::Usage,    KeyAction::FreeCamera,
                                    KeyAction::TvCamera,   KeyAction::NextTrack};
        if (std::ranges::find(kThere, action) == kThere.end())
            return;
    }
    switch (action) {
    case KeyAction::ShiftUp:
        pressed_.shiftUp = live();
        break;
    case KeyAction::ShiftDown:
        pressed_.shiftDown = live();
        break;
    case KeyAction::Neutral:
        pressed_.neutral = live();
        break;
    case KeyAction::Aero:
        pressed_.flaps = live();
        break;
    case KeyAction::Overtake:
        pressed_.overtake = live();
        break;
    case KeyAction::BoostLatch:
        boostLatched_ = live() && !boostLatched_;
        latchSawFull_ = false;
        break;
    case KeyAction::Camera:
        // While driving on its release, if that comes soon enough: held, it is for the seat
        if (live_ && !waiting())
            cameraKeyDown_ = Clock::now();
        else
            changeSeat();
        break;
    case KeyAction::FreeCamera:
        toggleFreeCamera();
        break;
    case KeyAction::TvCamera:
        toggleTvCamera();
        break;
    case KeyAction::Autopilot:
        setAutopilot(!autopilot());
        break;
    case KeyAction::Restart:
        restart();
        break;
    case KeyAction::Replay:
        if (rerun_)
            closeReplay();
        else
            openReplay();
        break;
    case KeyAction::Hud:
        hudShown_ = !hudShown_;
        emit hudShownChanged();
        break;
    case KeyAction::Headlights:
        lights_.turn(sky_.elevation, sky_.rain);
        break;
    case KeyAction::RacingLine:
        setSettings({{"racingLine", !settings_.racingLine}});
        break;
    case KeyAction::NextTrack:
        music_.next();
        break;
    case KeyAction::Mute:
        setSettings({{"audio.muted", !settings_.audio.muted}});
        break;
    case KeyAction::GtSimList:
        // Only where the list is
        if (settings_.hudLayout == "gt-sim")
            setSettings(
                {{"hud.gtSim.list", settings_.accLike.list == "relative" ? "standings" : "relative"}});
        break;
    case KeyAction::Odometer:
        setOdometerShown(!odometerShown_);
        break;
    case KeyAction::Usage:
        setUsageShown(!usageShown_);
        break;
    case KeyAction::PitLimiter:
        if (live_ && !waiting())
            live_->askCrew([](PitCrew& crew) { crew.stops().toggleLimiter(); });
        break;
    case KeyAction::MfdPage:
    case KeyAction::Mfd:
        if (mfdListens())
            mfd_->press(action == KeyAction::Mfd ? MfdPress::Toggle : MfdPress::NextTab);
        break;
    case KeyAction::MpsPresetCycle:
        if (live_ && !waiting())
            mfd_->nextPreset();
        break;
    case KeyAction::MpsPreset1:
    case KeyAction::MpsPreset2:
    case KeyAction::MpsPreset3:
    case KeyAction::MpsPreset4:
        if (live_ && !waiting())
            mfd_->choosePreset(static_cast<std::size_t>(action) -
                               static_cast<std::size_t>(KeyAction::MpsPreset1));
        break;
    case KeyAction::ExtraA:
    case KeyAction::ExtraB:
        if (live_ && !waiting())
            extraSwitches_.press(action == KeyAction::ExtraA ? 0 : 1, live_->state().place.forwards * 3.6);
        break;
    default:
        // Held ones are read each frame, and the rest isn't in the port yet
        break;
    }
}

bool SceneControls::mfdKey(const QKeyEvent& press) {
    // With Alt they move the seat
    if (!mfdListens() || press.modifiers().testFlag(Qt::AltModifier))
        return false;
    const std::string code = keyCodeOf(press);
    std::optional<MfdPress> does = pressTyped(settings_.keys, press.text().toStdString(), code);
    // One left on its original key goes by what that key types, above
    if (const auto found = keyActions_.find(code);
        !does && found != keyActions_.end() && originalDialLabel(found->second, code).empty())
        for (const auto& [action, way] : {std::pair{KeyAction::MfdUp, MfdPress::Up},
                                          {KeyAction::MfdDown, MfdPress::Down},
                                          {KeyAction::MfdPrev, MfdPress::Left},
                                          {KeyAction::MfdNext, MfdPress::Right}})
            if (found->second == action)
                does = way;
    if (!does)
        return false;
    mfd_->press(*does);
    return true;
}

void SceneControls::noteKey(const QKeyEvent& event) {
    const std::string code = keyCodeOf(event);
    if (code.empty())
        return;
    if (event.type() == QEvent::KeyRelease) {
        if (!event.isAutoRepeat())
            keys_.release(code);
        return;
    }
    keys_.press(code,
                seatPanel_    ? KeysDown::Owner::SeatPanel
                : takesKeys() ? KeysDown::Owner::Drive
                              : KeysDown::Owner::Menu,
                event.isAutoRepeat(), event.modifiers().testFlag(Qt::AltModifier));
    // What this keyboard prints there, for the settings to call it so
    const QString printed = printedOn(event);
    if (printed.isEmpty() || event.nativeScanCode() == 0)
        return;
    const std::string name = printed.toStdString();
    const auto known = settings_.keyNames.find(code);
    const bool usual = keyLabel(code, name) == keyLabel(code);
    if (usual ? known == settings_.keyNames.end()
              : known != settings_.keyNames.end() && known->second == name)
        return;
    PlayerSettings next = settings_;
    if (usual)
        next.keyNames.erase(code);
    else
        next.keyNames[code] = name;
    changeSettings(next);
}

void SceneControls::setWheel(const std::optional<WheelReading>& wheel) {
    wheel_ = wheelMayDrive(settings_.activeDevice) ? wheel : std::nullopt;
}

bool SceneControls::padDrives() const {
    return pad_ && !wheel_ && padMayDrive(settings_.activeDevice);
}

LookAngles SceneControls::looking() const {
    const PadSettings& pad = settings_.pad;
    if (!padDrives() || waiting() || fliesCamera() || !pad.freeLook || pad.steerStick == "right" ||
        pedalOnRightStick(pad.pedals))
        return {};
    return stickToLook(pad_->rightX, pad_->rightY,
                       {.range = pad.freeLookRange, .invertY = pad.freeLookInvertY});
}

bool SceneControls::menuKey(const QKeyEvent& press) {
    if (!livePaused_)
        return false;
    switch (press.key()) {
    case Qt::Key_Escape:
        resumeByKey();
        return true;
    case Qt::Key_Up:
    case Qt::Key_W:
        stepMenu(-1);
        return true;
    case Qt::Key_Down:
    case Qt::Key_S:
        stepMenu(1);
        return true;
    case Qt::Key_Return:
    case Qt::Key_Enter:
    case Qt::Key_Space:
        chooseAt(menuChoice_);
        return true;
    default: {
        // The view still changes; the car's keys do nothing
        const auto found = keyActions_.find(keyCodeOf(press));
        return found == keyActions_.end() || found->second != KeyAction::Camera;
    }
    }
}

void SceneControls::setSettingsOpen(bool open) {
    if (open == settingsOpen_)
        return;
    settingsOpen_ = open;
    if (!open)
        holdButtons();
    emit settingsOpenChanged();
}

void SceneControls::setResultsOpen(bool open) {
    if (open == resultsOpen_)
        return;
    resultsOpen_ = open;
    // What closed it isn't meant for the menu or the car as well
    holdButtons();
    emit resultsOpenChanged();
}

MenuButtons SceneControls::menuButtonsNow() const {
    MenuButtons out = deviceButtons_.menu;
    if (!pad_)
        return out;
    // The D-pad, ✕, ○, Options, □ and △
    for (const auto& [button, number] : {std::pair{MenuButton::Up, 12},
                                         {MenuButton::Down, 13},
                                         {MenuButton::Left, 14},
                                         {MenuButton::Right, 15},
                                         {MenuButton::Accept, 0},
                                         {MenuButton::Back, 1},
                                         {MenuButton::Start, 9},
                                         {MenuButton::Reset, 2},
                                         {MenuButton::Alt, 3}}) {
        bool& down = out[static_cast<std::size_t>(button)];
        down = down || pad_->held(number);
    }
    return out;
}

ButtonActions::Frame SceneControls::readActions() {
    const ButtonActions::Frame now =
        buttons_.update(settings_.padButtons, pad_, !padDrives() && (pad_ || wheel_), deviceButtons_.held);
    actionsHeld_ = now.held;
    return now;
}

void SceneControls::holdButtons() {
    readActions();
    menuBefore_ = menuButtonsNow();
}

void SceneControls::workButtons(const ButtonActions::Frame& actions) {
    const MenuButtons now = menuButtonsNow();
    const bool panelWas = seatPanel_;
    const bool mfdWas = mfdListens();
    const auto down = [&](MenuButton button) { return now[static_cast<std::size_t>(button)]; };
    const auto pressed = [&](MenuButton button) {
        return down(button) && !menuBefore_[static_cast<std::size_t>(button)];
    };
    // Before a round any button but the menu's goes on
    if (preRaceOn() && !settingsOpen_) {
        ActionSet does = actions.pressed;
        does.reset(static_cast<std::size_t>(PadAction::Pause));
        bool any = does.any();
        for (std::size_t i = 0; i < now.size(); i++)
            any = any || (i != static_cast<std::size_t>(MenuButton::Start) && now[i] && !menuBefore_[i]);
        if (has(actions.pressed, PadAction::Pause) || pressed(MenuButton::Start))
            setPaused(true);
        else if (any)
            preRace_.press(std::chrono::duration<double>(Clock::now().time_since_epoch()).count());
        menuBefore_ = now;
        return;
    }
    // Any button goes on from the podium, and does nothing else
    if (show_.takesScreen() && !waiting() && !settingsOpen_) {
        const auto newly = [&](std::size_t i) { return now[i] && !menuBefore_[i]; };
        bool any = actions.pressed.any();
        for (std::size_t i = 0; i < now.size(); i++)
            any = any || newly(i);
        if (any)
            show_.skip();
        menuBefore_ = now;
        return;
    }
    // Each menu closes with the button that opened it too, wherever that is
    const bool pause = has(actions.pressed, PadAction::Pause);
    const bool camera = has(actions.pressed, PadAction::Camera);
    if (settingsOpen_) {
        // Its own, through the menus' pad reading
    } else if (seatPanel_) {
        const Clock::time_point at = Clock::now();
        for (const auto& [button, by] : {std::pair{MenuButton::Left, -1}, std::pair{MenuButton::Right, 1}}) {
            if (!down(button) || (!pressed(button) && at < seatRepeats_))
                continue;
            seatRepeats_ = at + std::chrono::milliseconds(pressed(button) ? 300 : 60);
            stepSeat(seatRow_, by);
        }
        if (pressed(MenuButton::Up))
            setSeatRow(seatRow_ - 1);
        if (pressed(MenuButton::Down))
            setSeatRow(seatRow_ + 1);
        if (pressed(MenuButton::Accept))
            resetSeatRow(seatRow_);
        if (pressed(MenuButton::Reset))
            resetSeat();
        if (pressed(MenuButton::Back) || pressed(MenuButton::Alt) || pressed(MenuButton::Start) || pause ||
            camera)
            closeSeatPanel();
    } else if (livePaused_) {
        if (pressed(MenuButton::Start) || pressed(MenuButton::Back) || pause)
            resumeByKey();
        else if (pressed(MenuButton::Up))
            stepMenu(-1);
        else if (pressed(MenuButton::Down))
            stepMenu(1);
        else if (pressed(MenuButton::Accept))
            chooseAt(menuChoice_);
    } else if (clip_.opened()) {
        // Its dialog's
    } else if (pause) {
        setPaused(true);
    } else if (rerun_) {
        // The rest are its bar's
        if (camera)
            changeSeat();
        else if (has(actions.pressed, PadAction::FreeCamera))
            toggleFreeCamera();
        else if (has(actions.pressed, PadAction::TvCamera))
            toggleTvCamera();
    } else if (watching_) {
        if (camera)
            changeSeat();
        else if (has(actions.pressed, PadAction::FreeCamera))
            toggleFreeCamera();
        else if (has(actions.pressed, PadAction::TvCamera))
            toggleTvCamera();
        else if (pressed(MenuButton::Start))
            setPaused(true);
        else if (!fliesCamera() && (pressed(MenuButton::Left) || pressed(MenuButton::Right)))
            watchNext(pressed(MenuButton::Left) ? -1 : 1);
        else if (!fliesCamera() && pressed(MenuButton::Accept))
            watchDriver({});
    } else if (resultsOpen_) {
        // Its own too
    } else {
        // While a tow is offered and has no button of its own, Restart held is the tow's
        if (has(actions.pressed, PadAction::Restart)) {
            const bool own = wheel_ ? settings_.wheel.buttons[static_cast<std::size_t>(PadAction::TowToPit)].has_value()
                                    : buttonOf(settings_.padButtons, PadAction::TowToPit).has_value();
            restartHeld_ = towOffered() && !own;
            if (!restartHeld_)
                act(KeyAction::Restart);
        } else if (restartHeld_ && !has(actions.held, PadAction::Restart)) {
            restartHeld_ = false;
            // Let go before the tow began
            if (const auto& tow = live_->state().recovery; !tow || !tow->left)
                act(KeyAction::Restart);
        }
        for (const auto& [button, action] : {std::pair{PadAction::RacingLine, KeyAction::RacingLine},
                                             {PadAction::FreeCamera, KeyAction::FreeCamera},
                                             {PadAction::TvCamera, KeyAction::TvCamera},
                                             {PadAction::PitLimiter, KeyAction::PitLimiter},
                                             {PadAction::Hud, KeyAction::Hud},
                                             {PadAction::Mfd, KeyAction::Mfd},
                                             {PadAction::ExtraA, KeyAction::ExtraA},
                                             {PadAction::ExtraB, KeyAction::ExtraB},
                                             {PadAction::MpsPresetCycle, KeyAction::MpsPresetCycle},
                                             {PadAction::MpsPreset1, KeyAction::MpsPreset1},
                                             {PadAction::MpsPreset2, KeyAction::MpsPreset2},
                                             {PadAction::MpsPreset3, KeyAction::MpsPreset3},
                                             {PadAction::MpsPreset4, KeyAction::MpsPreset4}})
            if (has(actions.pressed, button))
                act(action);
    }
    // Not a press that closes a menu
    const bool mfd = mfdWas && mfdListens();
    const double nowMs = std::chrono::duration<double, std::milli>(Clock::now().time_since_epoch()).count();
    for (const MfdPress way : mfdWays_.update(actions, nowMs, mfd))
        mfd_->press(way);
    if (const auto press = mfdButton_.update(actions, nowMs, mfd))
        mfd_->press(*press);
    cameraHeld(camera && !panelWas, has(actions.held, PadAction::Camera));
    menuBefore_ = now;
}

} // namespace lcd
