#include "app/self_test.hpp"

#include "app/browser_model.hpp"
#include "app/garage_model.hpp"
#include "app/hud_model.hpp"
#include "app/mfd_model.hpp"
#include "app/race_model.hpp"
#include "app/ui_cues.hpp"
#include "content/setup_share.hpp"
#include "core/js_text.hpp"
#include "net/car_sign.hpp"
#include "sim/setup_sheet.hpp"
#include "tests/made_up_wire.hpp"

#include <QBuffer>
#include <QClipboard>
#include <QDataStream>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QtEndian>

#include <QMouseEvent>
#include <QQmlContext>
#include <QQmlExpression>
#include <QRegularExpression>
#include <QScreen>
#include <QTemporaryDir>
#include <QThread>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>

#include <array>
#include <cstdint>
#include <cstdio>
#include <stdexcept>

namespace lcd {

namespace {

/// The item of that name under `from` in the item tree (where a Repeater's items are), if any
QQuickItem* shownItem(QQuickItem* from, const QString& name) {
    if (from == nullptr)
        return nullptr;
    if (from->objectName() == name)
        return from;
    for (QQuickItem* child : from->childItems())
        if (QQuickItem* found = shownItem(child, name))
            return found;
    return nullptr;
}

/// The same, if it is to be seen
QQuickItem* visibleItem(QQuickItem* from, const QString& name) {
    QQuickItem* found = shownItem(from, name);
    return found != nullptr && found->isVisible() ? found : nullptr;
}

constexpr int kFramesPerSize = 12;
constexpr int kConverterStages = 5;
constexpr int kDeadlineMs = 240'000;
constexpr std::array<QSize, 6> kSizes{QSize(960, 540), QSize(640, 360), QSize(1100, 700),
                                      QSize(333, 777), QSize(1, 1),     QSize(1280, 720)};

} // namespace

SelfTest::SelfTest(RenderWindow& window, const int& validationMessages)
    : window_(window), validationMessages_(validationMessages) {
    window_.onFrame = [this] { frameShown(); };
    QObject::connect(&deadline_, &QTimer::timeout, &window_, [this] { finish("took too long"); });
    deadline_.setSingleShot(true);
    // A sanitizer makes everything many times slower
    const int seconds = qEnvironmentVariableIntValue("LCD_SELF_TEST_SECONDS");
    deadline_.start(seconds > 0 ? seconds * 1000 : kDeadlineMs);
}

void SelfTest::frameShown() {
    const VkExtent2D drawn = window_.renderer()->extent();
    timings_.add(window_.renderer()->gpuMilliseconds());
    sizes_.emplace(drawn.width, drawn.height);
    // A new size on every frame for a while, as when a person drags the window's edge, then each size for a
    // moment
    constexpr int dragFrames = 60;
    constexpr int sizesEnd = dragFrames + kFramesPerSize * static_cast<int>(kSizes.size());
    const int n = frames_++;
    if (n == 5)
        inputProblem_ = tryInput();
    if (n < dragFrames) {
        window_.resize(700 + 5 * n, 400 + 3 * n);
    } else if (n < sizesEnd) {
        if ((n - dragFrames) % kFramesPerSize == 0)
            window_.resize(kSizes[static_cast<std::size_t>((n - dragFrames) / kFramesPerSize)]);
    } else if (!windowModeDone_) {
        if (const char* problem = windowModeStep(n - sizesEnd))
            finish(problem);
    } else if (!graphicsDone_) {
        if (graphicsFrom_ < 0)
            graphicsFrom_ = n;
        if (const char* problem = graphicsStep(n - graphicsFrom_))
            finish(problem);
    } else if (converterStage_ < kConverterStages) {
        if (converterFrom_ < 0)
            converterFrom_ = n;
        if (const char* problem = converterStep(n - converterFrom_))
            finish(problem);
    } else if (!contentDone_) {
        if (contentFrom_ < 0)
            contentFrom_ = n;
        if (const char* problem = contentStep(n - contentFrom_))
            finish(problem);
    } else if (reopenedAt_ < 0) {
        reopenedAt_ = n;
        // Takes the surface away. Later, as this runs inside the drawing of a frame.
        QTimer::singleShot(0, &window_, [this] {
            window_.destroy();
            window_.show();
        });
    } else if (n == reopenedAt_ + kFramesPerSize) {
        finish(nullptr);
    }
}

const char* SelfTest::windowModeStep(int k) {
    // F11 makes the window fullscreen, drawn at the screen's size; Alt+Enter takes it back to its size before; the
    // settings follow each. Where the platform has no window manager to ask (a bare X server) only the asking is
    // checked.
    const auto key = [this](int code, Qt::KeyboardModifiers modifiers) {
        for (const QEvent::Type type : {QEvent::KeyPress, QEvent::KeyRelease}) {
            QKeyEvent event(type, code, modifiers);
            QCoreApplication::sendEvent(&window_, &event);
        }
    };
    const VkExtent2D drawn = window_.renderer()->extent();
    const QSize pixels = (QSizeF(window_.size()) * window_.devicePixelRatio()).toSize();
    const QSize screen = (QSizeF(window_.screen()->size()) * window_.devicePixelRatio()).toSize();
    const bool drawnAsWindow = static_cast<int>(drawn.width) == pixels.width() &&
                               static_cast<int>(drawn.height) == pixels.height();
    constexpr int kWaitFrames = 400;
    const SceneControls& scene = window_.scene();
    if (k == 0) {
        windowedSize_ = window_.size();
        key(Qt::Key_F11, Qt::NoModifier);
        if (!window_.fullscreenWanted() || scene.settings().windowMode != "fullscreen")
            return "F11 didn't ask for fullscreen, or the settings didn't keep it";
        modeStageFrom_ = k;
        return nullptr;
    }
    if (window_.fullscreenWanted()) {
        if (window_.windowStates().testFlag(Qt::WindowFullScreen) && drawnAsWindow && pixels == screen) {
            key(Qt::Key_Return, Qt::AltModifier);
            if (window_.fullscreenWanted() || scene.settings().windowMode != "windowed")
                return "Alt+Enter didn't ask for the window back, or the settings didn't keep it";
            modeStageFrom_ = k;
        } else if (k - modeStageFrom_ > kWaitFrames) {
            if (!noWindowManager())
                return "F11 didn't make the window fullscreen at the screen's size";
            std::printf("window mode: no window manager here, fullscreen asked for only\n");
            key(Qt::Key_Return, Qt::AltModifier);
            windowModeDone_ = true;
        }
        return nullptr;
    }
    if (!window_.windowStates().testFlag(Qt::WindowFullScreen) && window_.size() == windowedSize_ && drawnAsWindow) {
        windowModeDone_ = true;
    } else if (k - modeStageFrom_ > kWaitFrames) {
        return "Alt+Enter didn't bring the window back at its size";
    }
    return nullptr;
}

namespace {

/// A GLB of that description and data
QByteArray packed(const QJsonObject& gltf, const QByteArray& binary) {
    QByteArray text = QJsonDocument(gltf).toJson(QJsonDocument::Compact);
    while (text.size() % 4 != 0)
        text.append(' ');
    const auto word = [](QByteArray& to, std::uint32_t value) {
        for (int i = 0; i < 4; i++)
            to.append(static_cast<char>((value >> (8 * i)) & 0xffu));
    };
    QByteArray out;
    word(out, 0x46546c67u);
    word(out, 2);
    word(out, static_cast<std::uint32_t>(12 + 8 + text.size() + 8 + binary.size()));
    word(out, static_cast<std::uint32_t>(text.size()));
    word(out, 0x4e4f534au);
    out.append(text);
    word(out, static_cast<std::uint32_t>(binary.size()));
    word(out, 0x004e4942u);
    out.append(binary);
    return out;
}

/// A circuit's model of a road collider, one level square `lift` m up over the whole Test Pad, and the road
/// drawn as a square `kCopiedRoadDrawn` m above it (`Road_Asphalt` in `Track_Model`) around the lap's start,
/// which the fit lays on the collider; coloured terrain beside it `kCopiedTerrainBelow` m under the collider,
/// a gap the seams are filled over; and a wall collider along the first grid place at `kCopiedWallZ`, through
/// the car's right side; and a marshal's light as large as that wall, 9 m from it
QByteArray colliderModel(double lift) {
    constexpr float kLow = -600.0f;
    constexpr float kHigh = 700.0f;
    const auto y = static_cast<float>(lift);
    const std::array<float, 12> positions{kLow, y, kLow, kLow, y, kHigh, kHigh, y, kHigh, kHigh, y, kLow};
    // The drawn road on the start of the lap (its first sample at 0, 0), its edges within the lap's reach
    constexpr float kRoad = 20.0f;
    const std::array<float, 12> inside{-kRoad, y, -kRoad, -kRoad, y, kRoad, kRoad, y, kRoad, kRoad, y, -kRoad};
    // Wide enough for the pit lane beside the start
    constexpr float kTerrain = 200.0f;
    const auto low = static_cast<float>(lift - SelfTest::kCopiedTerrainBelow);
    const std::array<float, 12> terrain{-kTerrain, low, -kTerrain, -kTerrain, low, kTerrain,
                                        kTerrain,  low, kTerrain,  kTerrain,  low, -kTerrain};
    const auto wallZ = static_cast<float>(SelfTest::kCopiedWallZ);
    const std::array<float, 12> wall{-15.0f, y - 0.5f, wallZ, -15.0f, y + 1.5f, wallZ,
                                     5.0f,   y + 1.5f, wallZ, 5.0f,   y - 0.5f, wallZ};
    const std::array<float, 12> normals{0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 1, 0};
    const std::array<float, 8> uvs{0, 0, 0, 1, 1, 1, 1, 0};
    std::array<std::array<std::uint8_t, 4>, 4> green{};
    green.fill(SelfTest::kCopiedTerrainColour);
    const std::array<std::uint32_t, 6> indices{0, 1, 2, 0, 2, 3};
    QByteArray binary;
    QJsonArray views;
    const auto add = [&](const void* data, qsizetype bytes) {
        views.append(QJsonObject{{"buffer", 0}, {"byteOffset", binary.size()}, {"byteLength", bytes}});
        binary.append(static_cast<const char*>(data), bytes);
        return views.size() - 1;
    };
    const QJsonArray accessors{QJsonObject{{"bufferView", add(positions.data(), sizeof positions)},
                                           {"componentType", 5126},
                                           {"count", 4},
                                           {"type", "VEC3"},
                                           {"min", QJsonArray{kLow, y, kLow}},
                                           {"max", QJsonArray{kHigh, y, kHigh}}},
                               QJsonObject{{"bufferView", add(normals.data(), sizeof normals)},
                                           {"componentType", 5126},
                                           {"count", 4},
                                           {"type", "VEC3"}},
                               QJsonObject{{"bufferView", add(uvs.data(), sizeof uvs)},
                                           {"componentType", 5126},
                                           {"count", 4},
                                           {"type", "VEC2"}},
                               QJsonObject{{"bufferView", add(indices.data(), sizeof indices)},
                                           {"componentType", 5125},
                                           {"count", 6},
                                           {"type", "SCALAR"}},
                               QJsonObject{{"bufferView", add(inside.data(), sizeof inside)},
                                           {"componentType", 5126},
                                           {"count", 4},
                                           {"type", "VEC3"},
                                           {"min", QJsonArray{-kRoad, y, -kRoad}},
                                           {"max", QJsonArray{kRoad, y, kRoad}}},
                               QJsonObject{{"bufferView", add(terrain.data(), sizeof terrain)},
                                           {"componentType", 5126},
                                           {"count", 4},
                                           {"type", "VEC3"},
                                           {"min", QJsonArray{-kTerrain, low, -kTerrain}},
                                           {"max", QJsonArray{kTerrain, low, kTerrain}}},
                               QJsonObject{{"bufferView", add(wall.data(), sizeof wall)},
                                           {"componentType", 5126},
                                           {"count", 4},
                                           {"type", "VEC3"},
                                           {"min", QJsonArray{-15.0f, y - 0.5f, wallZ}},
                                           {"max", QJsonArray{5.0f, y + 1.5f, wallZ}}},
                               QJsonObject{{"bufferView", add(green.data(), sizeof green)},
                                           {"componentType", 5121},
                                           {"normalized", true},
                                           {"count", 4},
                                           {"type", "VEC4"}}};
    const QJsonObject primitive{{"attributes", QJsonObject{{"POSITION", 0}, {"NORMAL", 1}, {"TEXCOORD_0", 2}}},
                                {"indices", 3}};
    const QJsonObject drawn{{"attributes", QJsonObject{{"POSITION", 4}, {"NORMAL", 1}, {"TEXCOORD_0", 2}}},
                            {"indices", 3},
                            {"material", 0}};
    const QJsonObject barrier{{"attributes", QJsonObject{{"POSITION", 6}, {"NORMAL", 1}, {"TEXCOORD_0", 2}}},
                              {"indices", 3}};
    const QJsonObject light{{"attributes", QJsonObject{{"POSITION", 6}, {"NORMAL", 1}, {"TEXCOORD_0", 2}}},
                            {"indices", 3},
                            {"material", 2}};
    const QJsonObject ground{
        {"attributes", QJsonObject{{"POSITION", 5}, {"NORMAL", 1}, {"TEXCOORD_0", 2}, {"COLOR_0", 7}}},
        {"indices", 3},
        {"material", 1}};
    const QJsonObject gltf{
        {"asset", QJsonObject{{"version", "2.0"}}},
        {"materials", QJsonArray{QJsonObject{{"name", SelfTest::kCopiedRoadMaterial}}, QJsonObject{{"name", "terrain"}},
                                 QJsonObject{{"name", "FIAdigiFLAG"}}}},
        {"meshes", QJsonArray{QJsonObject{{"name", "Track_Collider_Road"}, {"primitives", QJsonArray{primitive}}},
                              QJsonObject{{"name", "Road_Asphalt"}, {"primitives", QJsonArray{drawn}}},
                              QJsonObject{{"name", "Terrain"}, {"primitives", QJsonArray{ground}}},
                              QJsonObject{{"name", "Track_Collider_Wall_Left"}, {"primitives", QJsonArray{barrier}}},
                              QJsonObject{{"name", "Marshal_Light"}, {"primitives", QJsonArray{light}}}}},
        {"nodes", QJsonArray{QJsonObject{{"name", "Track_Collider_Road"},
                                         {"mesh", 0},
                                         {"extras", QJsonObject{{"collider", "road"}, {"hidden", true}}}},
                             QJsonObject{{"name", "Track_Model"}, {"children", QJsonArray{2, 3, 5}}},
                             QJsonObject{{"name", "Road_Asphalt"},
                                         {"mesh", 1},
                                         {"translation", QJsonArray{0, SelfTest::kCopiedRoadDrawn, 0}}},
                             QJsonObject{{"name", "Terrain"}, {"mesh", 2}},
                             QJsonObject{{"name", "Track_Collider_Wall_Left"},
                                         {"mesh", 3},
                                         {"extras", QJsonObject{{"collider", "wall"}, {"hidden", true}}}},
                             QJsonObject{{"name", "Marshal_Light"},
                                         {"mesh", 4},
                                         {"translation", QJsonArray{0, 0, -9}}}}},
        {"scenes", QJsonArray{QJsonObject{{"nodes", QJsonArray{0, 1, 4}}}}},
        {"scene", 0},
        {"bufferViews", views},
        {"accessors", accessors},
        {"buffers", QJsonArray{QJsonObject{{"byteLength", binary.size()}}}}};
    return packed(gltf, binary);
}

/// What stands beside that circuit: upright cards of leaves, 6 m wide and high, in a row beside the lap's
/// start. In one tile that blends, a level near and a plainer one from 30 m on; and in one that doesn't.
QByteArray sceneryModel(double lift) {
    const auto y = static_cast<float>(lift);
    const std::array<float, 12> card{-3, 0, 0, 3, 0, 0, 3, 6, 0, -3, 6, 0};
    const std::array<float, 12> normals{0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 1, 0};
    const std::array<float, 8> uvs{0, 1, 1, 1, 1, 0, 0, 0};
    const std::array<std::uint32_t, 6> indices{0, 1, 2, 0, 2, 3};
    constexpr int kTrees = 12;
    std::array<float, std::size_t{3} * kTrees> places{};
    std::array<float, std::size_t{3} * kTrees> tints{};
    for (std::size_t i = 0; i < kTrees; i++) {
        places[3 * i] = -40.0f + 12.0f * static_cast<float>(i);
        places[3 * i + 1] = y;
        places[3 * i + 2] = -14.0f;
        tints[3 * i] = 1.0f;
        tints[3 * i + 1] = 0.5f + 0.04f * static_cast<float>(i);
        tints[3 * i + 2] = 0.6f;
    }
    // Leaves with gaps between them
    QImage leaves(16, 16, QImage::Format_RGBA8888);
    for (int v = 0; v < 16; v++)
        for (int u = 0; u < 16; u++)
            leaves.setPixelColor(u, v, QColor(60, 120, 40, (u / 3 + v / 3) % 2 == 0 ? 255 : 0));
    QByteArray png;
    QBuffer file(&png);
    if (!file.open(QIODevice::WriteOnly) || !leaves.save(&file, "PNG"))
        throw std::runtime_error("The made-up leaves can't be written");
    png.append(QByteArray((4 - png.size() % 4) % 4, '\0'));
    QByteArray binary;
    QJsonArray views;
    const auto view = [&](const void* data, qsizetype bytes) {
        views.append(QJsonObject{{"buffer", 0}, {"byteOffset", binary.size()}, {"byteLength", bytes}});
        binary.append(static_cast<const char*>(data), bytes);
        return views.size() - 1;
    };
    const auto numbers = [&](const auto& of, int type, const char* shape, int count) {
        return QJsonObject{{"bufferView", view(of.data(), sizeof of)},
                           {"componentType", type},
                           {"count", count},
                           {"type", shape}};
    };
    const QJsonArray accessors{numbers(card, 5126, "VEC3", 4),        numbers(normals, 5126, "VEC3", 4),
                               numbers(uvs, 5126, "VEC2", 4),         numbers(indices, 5125, "SCALAR", 6),
                               numbers(places, 5126, "VEC3", kTrees), numbers(tints, 5126, "VEC3", kTrees)};
    const auto picture = view(png.constData(), png.size());
    const auto mesh = [](int material) {
        return QJsonObject{
            {"primitives", QJsonArray{QJsonObject{
                               {"attributes", QJsonObject{{"POSITION", 0}, {"NORMAL", 1}, {"TEXCOORD_0", 2}}},
                               {"indices", 3},
                               {"material", material}}}}};
    };
    const auto node = [](int of, const char* tile, int level, double from, bool fade) {
        QJsonObject extras{{"tile", tile}, {"level", level}, {"from", from}, {"fade", fade}};
        if (level == 0)
            extras["until"] = 30.0;
        return QJsonObject{
            {"mesh", of},
            {"extras", extras},
            {"extensions",
             QJsonObject{{"EXT_mesh_gpu_instancing",
                          QJsonObject{{"attributes", QJsonObject{{"TRANSLATION", 4}, {"_COLOR_0", 5}}}}}}}};
    };
    const QJsonArray needs{"EXT_mesh_gpu_instancing"};
    const QJsonObject gltf{
        {"asset", QJsonObject{{"version", "2.0"}}},
        {"extensionsUsed", needs},
        {"extensionsRequired", needs},
        {"images", QJsonArray{QJsonObject{{"bufferView", picture}, {"mimeType", "image/png"}}}},
        {"textures", QJsonArray{QJsonObject{{"source", 0}}}},
        {"materials", QJsonArray{QJsonObject{{"alphaMode", "MASK"},
                                             {"extras", QJsonObject{{"edgeFade", true}}},
                                             {"pbrMetallicRoughness",
                                              QJsonObject{{"baseColorTexture", QJsonObject{{"index", 0}}}}}},
                                 QJsonObject{{"name", "bark"}}}},
        {"meshes", QJsonArray{mesh(0), mesh(1)}},
        {"nodes", QJsonArray{node(0, "blends", 0, 0.0, true), node(1, "blends", 1, 30.0, true),
                             node(1, "changes", 0, 0.0, false), node(0, "changes", 1, 30.0, false)}},
        {"scenes", QJsonArray{QJsonObject{{"nodes", QJsonArray{0, 1, 2, 3}}}}},
        {"bufferViews", views},
        {"accessors", accessors},
        {"buffers", QJsonArray{QJsonObject{{"byteLength", binary.size()}}}}};
    return packed(gltf, binary);
}

/// Gives a model's first part colours at its vertices: its normals, for want of any others
void colourPart(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        throw std::runtime_error("The copied car's model can't be read");
    const QByteArray old = file.readAll();
    file.close();
    const auto length = qFromLittleEndian<quint32>(old.constData() + 12);
    QJsonObject gltf = QJsonDocument::fromJson(old.mid(20, length)).object();
    QJsonArray meshes = gltf["meshes"].toArray();
    QJsonObject mesh = meshes.at(0).toObject();
    QJsonArray parts = mesh["primitives"].toArray();
    QJsonObject part = parts.at(0).toObject();
    QJsonObject attributes = part["attributes"].toObject();
    const QJsonValue normals = attributes.value("NORMAL");
    attributes.insert("COLOR_0", normals);
    part["attributes"] = attributes;
    parts[0] = part;
    mesh["primitives"] = parts;
    meshes[0] = mesh;
    gltf["meshes"] = meshes;
    QByteArray text = QJsonDocument(gltf).toJson(QJsonDocument::Compact);
    while (text.size() % 4 != 0)
        text.append(' ');
    QByteArray out = old.first(20) + text + old.mid(20 + length);
    qToLittleEndian(static_cast<quint32>(out.size()), out.data() + 8);
    qToLittleEndian(static_cast<quint32>(text.size()), out.data() + 12);
    if (!file.open(QIODevice::WriteOnly) || file.write(out) < 0)
        throw std::runtime_error("The copied car's model can't be written");
}

} // namespace

void SelfTest::writeContent(const std::filesystem::path& builtIn, const std::filesystem::path& into) {
    namespace fs = std::filesystem;
    const fs::path from = builtIn / "cars/pontiac-bonneville-1958";
    const fs::path to = into / "self-test";
    fs::create_directories(to / "tracks/pad-copy");
    fs::copy(from / "cars", to / "cars", fs::copy_options::recursive);
    colourPart(QString::fromStdString((to / "cars/bonneville-58/bonneville-58.glb").string()));
    // The copy is drawn from a model of its own, as a mod circuit is, and driven on its road collider
    QFile data(QString::fromStdString((builtIn / "tracks/test_pad/track_data.json").string()));
    if (!data.open(QIODevice::ReadOnly))
        throw std::runtime_error("The built-in circuit's track_data.json can't be read");
    QJsonObject track = QJsonDocument::fromJson(data.readAll()).object();
    QJsonObject metadata = track["metadata"].toObject();
    metadata["mesh"] = QJsonObject{{"url", kCopiedModel},
                                   {"cutMaterials", QJsonArray{"nothing"}},
                                   {"conformSurfaces", true},
                                   {"scenery", QJsonArray{kCopiedScenery}},
                                   {"roadMaterials", QJsonArray{kCopiedRoadMaterial}}};
    track["metadata"] = metadata;
    // A pit lane down the start straight past the drawn road, `kCopiedPitZ` m off the lap: the pit road is laid on
    // the terrain there
    QJsonArray centreline;
    for (double x = 30; x <= 190; x += 4)
        centreline.append(QJsonArray{x, 0.0, kCopiedPitZ * std::clamp(std::min(x - 30, 190 - x) / 30, 0.0, 1.0)});
    track["pitLane"] = QJsonObject{{"v", 2}, {"leaveM", 15}, {"rejoinM", 145}, {"centerline", centreline}};
    QFile copied(QString::fromStdString((to / "tracks/pad-copy/track_data.json").string()));
    if (!copied.open(QIODevice::WriteOnly) || copied.write(QJsonDocument(track).toJson()) < 0)
        throw std::runtime_error("The self-test's circuit can't be written");
    QFile model(QString::fromStdString((to / kCopiedModel).string()));
    if (!model.open(QIODevice::WriteOnly) || model.write(colliderModel(kCopiedRoadLift)) < 0)
        throw std::runtime_error("The self-test's circuit model can't be written");
    QFile scenery(QString::fromStdString((to / kCopiedScenery).string()));
    if (!scenery.open(QIODevice::WriteOnly) || scenery.write(sceneryModel(kCopiedRoadLift)) < 0)
        throw std::runtime_error("The copied circuit's scenery can't be written");
    QFile file(QString::fromStdString((from / "mod.json").string()));
    if (!file.open(QIODevice::ReadOnly))
        throw std::runtime_error("The built-in car's mod.json can't be read");
    QJsonObject manifest = QJsonDocument::fromJson(file.readAll()).object();
    manifest["id"] = "lcd.self-test";
    manifest["name"] = "Self-test copies";
    QJsonArray cars = manifest["cars"].toArray();
    QJsonObject car = cars.at(0).toObject();
    car["id"] = "bonneville-copy";
    car["title"] = car["title"].toString() + " (copy)";
    cars = {car};
    manifest["cars"] = cars;
    // Two layouts of one venue, the copy second: the browser shows it only when it is chosen
    const auto layout = [](const char* id, const char* name) {
        return QJsonObject{{"id", id},
                           {"name", "Self-test Pad"},
                           {"layout", name},
                           {"country", "LibreCorsa"},
                           {"city", "Proving Ground"},
                           {"lengthM", 1800},
                           {"turns", 6},
                           {"direction", "clockwise"},
                           {"data", "tracks/pad-copy/track_data.json"}};
    };
    manifest["tracks"] = QJsonArray{layout("pad-other", "Other"), layout("pad-copy", "Copy")};
    QFile out(QString::fromStdString((to / "mod.json").string()));
    if (!out.open(QIODevice::WriteOnly) || out.write(QJsonDocument(manifest).toJson()) < 0)
        throw std::runtime_error("The self-test's package can't be written");
}

namespace {

constexpr int kReplayStages = 8;

} // namespace

const char* SelfTest::graphicsStep(int k) {
    struct Choice {
        const char* quality;
        double renderScale;
        bool sharpLow;
        bool sharpen;
    };
    // The last one is the settings' own at the start
    constexpr std::array kChoices{Choice{"low", 1.0, false, false},   Choice{"low", 0.5, true, true},
                                  Choice{"medium", 0.7, false, true}, Choice{"medium", 1.0, false, true},
                                  Choice{"high", 0.6, false, true},   Choice{"high", 1.5, false, true},
                                  Choice{"high", 0.6, false, false},  Choice{"low", 1.5, false, false},
                                  Choice{"high", 1.0, false, false}};
    constexpr int kFramesEach = 4;
    const auto n = static_cast<std::size_t>(k / kFramesEach);
    // With both mirrors, but for the car's own on Low, and in the rain, which falls on the glass
    if (k == 0) {
        // Among other cars, which the computer drives from here on
        window_.setField({.cars = 3, .ids = {}, .apart = 14.0});
        graphicsSeat_ = window_.scene().seatName();
        window_.scene().setAutopilot(true);
        window_.scene().setSeatName("cockpit");
        window_.scene().setSettings({{"hud.virtualMirror", "always"}, {"racingLineStyle.edges", true}});
        window_.scene().chooseWeather("heavy_rain");
    }
    // A few people around the car, of each kind, as the Test Pad has nobody. Once more before they are looked for: on a
    // slow computer the car has driven past them by then, and those behind the camera aren't drawn
    if (k == 0 || k == static_cast<int>(kChoices.size() - 1) * kFramesEach) {
        Crowd people;
        const std::array<double, 3>& car = window_.scene().state().carPlace;
        for (int i = 0; i < 60; i++)
            people.people.push_back(
                {.place = {car[0] + 6.0 * (i % 8 - 4), car[1], car[2] + 6.0 * (i / 8 - 4)},
                 .seed = i * 1.7,
                 .kind = i % 5 == 0 ? Spectator::Kind::Marshal : Spectator::Kind::Seated});
        window_.showPeople(people);
    }
    if (n < kChoices.size() && k % kFramesEach == 0) {
        const Choice& c = kChoices[n];
        // Near the player again
        if (window_.scene().live())
            window_.scene().startOthers();
        window_.scene().setSettings({{"graphics.quality", c.quality},
                                     {"graphics.renderScale", c.renderScale},
                                     {"graphics.sharpLow", c.sharpLow},
                                     {"graphics.sharpen", c.sharpen}});
        // Another size of the window at the same moment, now and then
        if (n % 3 == 1)
            window_.resize(windowedSize_ - QSize(10 * static_cast<int>(n), 0));
    } else if (n < kChoices.size() && k % kFramesEach == kFramesEach - 1 &&
               window_.devicePixelRatio() == 1.0) {
        const VkExtent2D window = window_.renderer()->extent();
        const VkExtent2D scene = window_.renderer()->sceneExtent();
        const double wanted = std::round(window.width * kChoices[n].renderScale);
        if (scene.width != static_cast<std::uint32_t>(wanted))
            return "the scene wasn't drawn at the resolution chosen";
        // From nearby the other cars are whole, but on Low
        const auto [whole, plainer, far] = window_.renderer()->othersShown();
        if (window_.scene().live() && (std::string_view(kChoices[n].quality) == "low" ? plainer : whole) == 0)
            return "the other cars weren't drawn, or not as plain as they should be";
        // The rain has their headlamps on, and all three are near; the player's own beam isn't one of them
        if (window_.scene().live() && window_.renderer()->othersBeamsShown() !=
                                          (std::string_view(kChoices[n].quality) == "low" ? 2U : 3U))
            return "the other cars' headlamps don't light the circuit";
        // Rain clouds, but for Low, whose sky has flat ones
        if (window_.scene().live() &&
            window_.renderer()->cloudsShown() != (std::string_view(kChoices[n].quality) != "low"))
            return "clouds were drawn on Low, or not on Medium or High";
    }
    if (n >= kChoices.size() && ghostFrom_ >= 0) {
        // Drawn alone on the circuit, after some frames with other cars and without it
        SceneControls& scene = window_.scene();
        const std::string own = scene.lapOwner().modCar;
        // Then another car's lap, whose ghost looks like that car, and the best, which looks like the
        // player's
        const std::string looks = ghostStage_ == 1 ? std::string(kCopiedCar) : own;
        const bool drawn = window_.renderer()->ghostShown() && scene.ghostCar().body() &&
                           scene.ghostCar().body()->car->id == looks;
        if (!drawn && k - ghostFrom_ < (ghostStage_ == 0 ? 12 : 600)) {
            // It is left behind while the other car is read
            if (ghostStage_ == 1 && (k - ghostFrom_) % 10 == 9)
                raceAnothersGhost();
            return nullptr;
        }
        if (!drawn)
            return ghostStage_ == 0   ? "the ghost wasn't drawn"
                   : ghostStage_ == 1 ? "the ghost doesn't look like the car that drove its lap"
                                      : "the ghost of the best lap doesn't look like the player's car";
        ghostFrom_ = k;
        if (ghostStage_++ == 0) {
            raceAnothersGhost();
            return nullptr;
        }
        if (ghostStage_ == 2) {
            scene.raceGhost({});
            scene.useLaps(LapFiles(std::filesystem::path(ghostFolder_.path().toStdString()) / "again"));
            scene.keepLap(ghostLap(25.0, 600000.0));
            scene.waitForLap();
            return nullptr;
        }
        window_.scene().useLaps(std::nullopt);
        window_.scene().setLive(false);
        // The rest goes on among the others
        window_.setField({.cars = 3, .ids = {}, .apart = 14.0});
        window_.resize(windowedSize_);
        graphicsDone_ = true;
    } else if (n >= kChoices.size() && replayFrom_ >= 0 && replayStage_ < kReplayStages) {
        return replayStep(k - replayFrom_);
    } else if (n >= kChoices.size()) {
        if (window_.renderer()->ghostShown())
            return "a ghost was drawn among other cars";
        if (window_.scene().live() && window_.scene().mirrorPlace().isEmpty())
            return "the HUD's mirror wasn't drawn";
        if (window_.scene().live() && window_.scene().othersMoving() == 0)
            return "the computer's cars don't drive";
        if (window_.scene().live() && window_.scene().hasCarSound() && window_.scene().heardCars().count == 0)
            return "the computer's cars aren't heard";
        if (window_.scene().live() && !window_.renderer()->wetsGlass())
            return "no rain was drawn on the windscreen";
        if (window_.scene().live() &&
            window_.renderer()->linePieces() <= window_.scene().state().racingLine.size())
            return "the racing line or the road's edges weren't drawn";
        // They are behind it once the replay is over
        if (replayFrom_ < 0 && window_.renderer()->crowdShown() == 0)
            return "nobody was drawn in the stands";
        if (window_.scene().live() && replayFrom_ < 0) {
            replayFrom_ = k;
            return nullptr;
        }
        window_.scene().chooseWeather("clear");
        window_.scene().setSettings({{"hud.virtualMirror", "auto"}, {"racingLineStyle.edges", false}});
        window_.scene().setSeatName(graphicsSeat_);
        if (window_.scene().live() && !window_.scene().lapOwner().trackId.empty()) {
            window_.setField({});
            // Which stopped the drive
            window_.scene().setAutopilot(true);
            window_.scene().useLaps(LapFiles(std::filesystem::path(ghostFolder_.path().toStdString())));
            window_.scene().keepLap(ghostLap(25.0, 600000.0));
            window_.scene().waitForLap();
            ghostFrom_ = k;
            return nullptr;
        }
        window_.scene().setLive(false);
        window_.resize(windowedSize_);
        graphicsDone_ = true;
    }
    return nullptr;
}

const char* SelfTest::tryCareer() {
    SceneControls& scene = window_.scene();
    CareerModel& careers = scene.careers();
    QQuickItem* root = window_.overlay()->root()->window()->contentItem();
    const auto item = [root](const QString& name) { return visibleItem(root, name); };
    const auto settle = [&] {
        for (int i = 0; i < 4; i++) {
            QCoreApplication::sendPostedEvents();
            window_.overlay()->polish();
        }
    };
    const auto press = [&](int key) {
        QKeyEvent down(QEvent::KeyPress, key, Qt::NoModifier);
        QCoreApplication::sendEvent(&window_, &down);
        QKeyEvent up(QEvent::KeyRelease, key, Qt::NoModifier);
        QCoreApplication::sendEvent(&window_, &up);
        settle();
    };
    // Its cards come and go in a movement: wait for the focus
    const auto on = [&](const QString& name) {
        for (int i = 0; i < 200; i++) {
            const QQuickItem* there = item(name);
            if (there != nullptr && there->hasActiveFocus())
                return true;
            QThread::msleep(5);
            settle();
        }
        return false;
    };
    const auto choose = [&](const QString& name) {
        QQuickItem* there = item(name);
        if (there == nullptr)
            return false;
        there->forceActiveFocus();
        press(Qt::Key_Return);
        return true;
    };

    QTemporaryDir folder;
    careers.useFolder(folder.path().toStdString());
    if (!choose("railCareer") || item("careerScreen") == nullptr)
        return "Career on the title screen didn't open its screen";
    if (!on("careerDiscipline0"))
        return "the career's screen didn't put the cursor on its first discipline";
    press(Qt::Key_Return);
    if (!on("careerSeries0"))
        return "a discipline doesn't ask for its first series";
    press(Qt::Key_Return);
    if (careers.save().careers.size() != 1 || careers.career().isEmpty())
        return "a chosen series began no career";
    if (!on("careerStart"))
        return "a new career isn't before its first season";
    const auto season = [&]() -> const career::Season& { return *careers.save().careers.front().season; };

    // Its settings, and a calendar of the player's own
    const std::vector<std::string> order = season().settings.circuits;
    if (!choose("careerCircuits") || !on("careerPickApply"))
        return "Pick circuits didn't open";
    if (!choose("careerPick0"))
        return "the calendar shows no circuits";
    item("careerPickApply")->forceActiveFocus();
    press(Qt::Key_Return);
    if (item("careerPickApply") == nullptr)
        return "a calendar with a round missing was taken";
    if (!choose("careerPick0"))
        return "a circuit can't be put back";
    item("careerPickApply")->forceActiveFocus();
    press(Qt::Key_Return);
    if (!on("careerCircuits") || season().settings.circuits.size() != order.size() ||
        season().settings.circuits.back() != order.front() || season().settings.circuits.front() != order[1])
        return "the calendar wasn't kept, or the cursor didn't come back from it";

    if (!choose("careerStart") || !on("careerStartConfirm"))
        return "Start season didn't ask first";
    if (season().started)
        return "a season started before it was confirmed";
    press(Qt::Key_Return);
    if (!season().started || !on("careerObjectivesDone"))
        return "a season's start doesn't tell its objectives";
    press(Qt::Key_Return);
    for (int i = 0; i < 100 && item("careerObjectivesDone") != nullptr; i++) {
        QThread::msleep(5);
        settle();
    }
    QQuickItem* race = item("careerRace");
    if (race == nullptr)
        return "a started season doesn't show its next race";
    // Not one of the career's cars or circuits is here
    if (race->property("reason").toString().isEmpty())
        return "a round without its car and circuit can be raced";

    const career::Length length = season().race.length;
    if (!choose("careerRaceSettings"))
        return "a started season has no race settings";
    for (int i = 0; i < 100 && item("careerRaceSettings")->hasActiveFocus(); i++) {
        QThread::msleep(5);
        settle();
    }
    press(Qt::Key_Right);
    if (season().race.length == length)
        return "the race's length can't be changed between rounds";
    press(Qt::Key_Escape);
    if (!on("careerRaceSettings"))
        return "Esc didn't close the race settings onto their button";

    // Its pages, by the views' own keys and the tabs'
    QQuickItem* views = item("careerViews");
    views->forceActiveFocus();
    press(Qt::Key_Right);
    if (views->property("value") != "schedule" || item("careerRound0") == nullptr)
        return "the season's schedule doesn't open";
    press(Qt::Key_Right);
    press(Qt::Key_Right);
    if (views->property("value") != "scoring" || item("careerRound0") != nullptr)
        return "the season's scoring doesn't open";
    press(Qt::Key_E);
    if (item("careerTabs")->property("value") != "ladder")
        return "E didn't step to the career's ladder";
    const QString series = QString::fromStdString(season().series);
    if (!on("careerNode_" + series))
        return "the ladder doesn't put the cursor on the series raced";
    press(Qt::Key_Return);
    for (int i = 0; i < 100 && item("careerNode_" + series)->hasActiveFocus(); i++) {
        QThread::msleep(5);
        settle();
    }
    if (item("careerNode_" + series)->hasActiveFocus())
        return "a series of the ladder doesn't open";
    if (item("careerTakeSeries") != nullptr)
        return "the series raced can be chosen again";
    press(Qt::Key_Escape);
    if (!on("careerNode_" + series))
        return "Esc didn't close the series onto its place on the ladder";
    press(Qt::Key_E);
    if (item("careerTabs")->property("value") != "history")
        return "E didn't step to the career's history";

    // Back to all of them, and out; it is there again once read anew
    press(Qt::Key_Escape);
    if (!on("careerContinue0"))
        return "Esc didn't go back to all careers";
    press(Qt::Key_Escape);
    if (item("careerScreen") != nullptr || !on("railCareer"))
        return "Esc didn't close the career's screen onto its entry";
    if (careers.status().isEmpty())
        return "the title screen says nothing of the career under way";
    careers.useFolder(folder.path().toStdString());
    if (careers.save().careers.size() != 1 || !season().started)
        return "a career isn't kept";

    if (!choose("railCareer") || item("careerRaceSettings") == nullptr)
        return "the career's screen didn't open on the one open last";
    press(Qt::Key_Escape);
    if (!on("careerContinue0") || !choose("careerDelete0"))
        return "the career can't be deleted";
    auto* question = window_.overlay()->root()->findChild<QObject*>("careerDeleteCard");
    if (question == nullptr || !question->property("visible").toBool() || careers.save().careers.empty())
        return "a career was deleted without asking";
    QMetaObject::invokeMethod(question, "finish", Q_ARG(QVariant, QStringLiteral("confirmed")));
    settle();
    if (!careers.save().careers.empty())
        return "a confirmed delete left the career";
    if (!on("careerDiscipline0"))
        return "a delete lost the cursor";
    press(Qt::Key_Escape);
    careers.useFolder(std::nullopt);
    return item("careerScreen") == nullptr ? nullptr : "Esc didn't close the empty career's screen";
}

namespace {

/// A piece of music: 20 s of one tone
void writeMusic(const QString& file) {
    QDir().mkpath(QFileInfo(file).path());
    QFile out(file);
    if (!out.open(QIODevice::WriteOnly))
        return;
    constexpr quint32 kFrames = 20 * 8000;
    QDataStream to(&out);
    to.setByteOrder(QDataStream::LittleEndian);
    out.write("RIFF");
    to << quint32(36 + 2 * kFrames);
    out.write("WAVEfmt ");
    to << quint32(16) << quint16(1) << quint16(1) << quint32(8000) << quint32(16'000) << quint16(2)
       << quint16(16);
    out.write("data");
    to << quint32(2 * kFrames);
    for (quint32 i = 0; i < kFrames; i++)
        to << qint16(6000.0 * std::sin(i * 0.3));
}

/// Its files are read by a thread of its own
bool heard(SceneControls& scene, const std::function<bool()>& what) {
    for (int i = 0; i < 1000; i++) {
        scene.followMusic();
        if (what())
            return true;
        QThread::msleep(5);
    }
    return false;
}

} // namespace

const char* SelfTest::tryOffers() {
    SceneControls& scene = window_.scene();
    auto* cars = static_cast<BrowserModel*>(scene.carBrowser());
    auto* circuits = static_cast<BrowserModel*>(scene.circuitBrowser());
    const std::string carPackage = "self.test-car";
    Catalogue offered;
    offered.published = 1;
    CataloguePackage car;
    car.id = carPackage;
    car.name = "Far car";
    car.bytes = 29'000'000;
    car.credit.author = "Somebody";
    car.cars = {{"far", "Far Car", "", "", "gt3", 2020, ""}};
    CataloguePackage ring;
    ring.id = "self.test-ring";
    ring.name = "Far ring";
    ring.bytes = 5'000'000;
    ring.tracks = {{"gp",
                    "Far Ring",
                    "GP",
                    "Japan",
                    "",
                    "clockwise",
                    3000,
                    9,
                    {{0, 0}, {300, 0}, {300, 100}, {0, 100}}}};
    offered.packages = {car, ring};
    scene.downloads().pretendCatalogue(offered);

    const QString farCar = "mod:self.test-car/far";
    const QVariantMap card = cars->cards().value(farCar).toMap();
    if (card.value("offer").toMap().value("size") != "29 MB")
        return "the car browser doesn't offer the content server's car with its size";
    if (circuits->cards().value("mod:self.test-ring/gp").toMap().value("outline").isNull())
        return "the circuit browser doesn't draw the content server's circuit";
    cars->select(farCar);
    if (cars->detail().value("action").toMap().value("label") != "Download")
        return "the car browser's detail doesn't offer Download";
    // Here the server is never asked: the download is refused, and says so on the card
    if (cars->run(farCar) ||
        cars->cards().value(farCar).toMap().value("offer").toMap().value("state") != "failed" ||
        cars->detail().value("action").toMap().value("label") != "Try again")
        return "a download that couldn't begin wasn't said on the card";
    cars->pick("show", "offered");
    if (cars->shownOf() != "1 of " + QString::number(scene.gameContent()->cars.size() + 1) + " cars")
        return "Show › To download doesn't list what the server has";
    cars->clearAll();
    // Switched off, nothing is offered
    scene.setSettings({{"desktop.downloads", false}});
    const bool gone = !cars->cards().contains(farCar);
    scene.setSettings({{"desktop.downloads", true}});
    if (!gone)
        return "with downloads switched off, the browsers still offer the server's cars";
    if (!cars->cards().contains(farCar))
        return "switched on again, the browsers don't offer the server's cars";
    scene.downloads().pretendCatalogue({});
    if (cars->cards().contains(farCar))
        return "the server's cars stayed after its catalogue changed";
    return nullptr;
}

const char* SelfTest::tryMusic() {
    SceneControls& scene = window_.scene();
    Soundtrack& music = scene.music();
    if (!music.available())
        return nullptr;
    QQuickItem* root = window_.overlay()->root();
    const auto item = [root](const char* name) { return visibleItem(root, name); };
    const auto press = [&](const char* name) {
        QQuickItem* button = item(name);
        if (button == nullptr)
            return false;
        QMetaObject::invokeMethod(button, "clicked");
        window_.overlay()->polish();
        return true;
    };
    const auto name = [&] {
        const QQuickItem* at = item("titleMusicName");
        return at != nullptr ? at->property("text").toString() : QString();
    };
    scene.followMusic();
    if (!music.tracks().isEmpty() || !music.title().isEmpty() || item("titleMusic") != nullptr)
        return "there is music without any";
    const PlayerSettings before = scene.settings();
    writeMusic(music.folder() + "/menu/A piece.wav");
    writeMusic(music.folder() + "/air.wav");
    music.refresh();
    if (music.tracks().size() != 2 || !heard(scene, [&] { return !music.title().isEmpty(); }))
        return "the player's music doesn't play in the menus";
    window_.overlay()->polish();
    if (name() != music.title() || !music.announced() || item("musicToast") == nullptr)
        return "the title screen doesn't say what plays";
    const QString first = music.title();
    if (!press("titleNextTrack") || !heard(scene, [&] { return music.title() != first; }) ||
        music.number() < 2)
        return "the next piece doesn't come";
    if (!press("titleMusicSwitch") || !scene.settings().audio.musicMuted || name() != "Music off" ||
        item("titleNextTrack") != nullptr)
        return "the title screen doesn't switch the music off";
    if (!press("titleMusicSwitch") || scene.settings().audio.musicMuted ||
        !heard(scene, [&] { return !music.title().isEmpty(); }))
        return "the title screen doesn't switch the music on again";
    // Without the one that plays, the other
    const QString last = music.title();
    const QVariantList tracks = music.tracks();
    for (const QVariant& it : tracks)
        if (it.toMap()["title"] == last)
            music.choose(it.toMap()["id"].toString(), false);
    if (scene.settings().audio.musicOff.size() != 1 ||
        !heard(scene, [&] { return !music.title().isEmpty() && music.title() != last; }))
        return "a piece switched off plays on";
    scene.changeSettings(before);
    return nullptr;
}

const char* SelfTest::tryMusicOnTrack() {
    SceneControls& scene = window_.scene();
    Soundtrack& music = scene.music();
    if (!music.available())
        return nullptr;
    QQuickItem* root = window_.overlay()->root();
    const PlayerSettings before = scene.settings();
    const auto here = [&](auto&& holds) {
        return [&scene, holds](const DriveState&) {
            scene.followMusic();
            return holds();
        };
    };
    writeMusic(music.folder() + "/race/One.wav");
    writeMusic(music.folder() + "/race/Two.wav");
    music.refresh();
    if (!driveUntil(3.0, here([&] { return music.title().isEmpty(); })))
        return "music plays while driving with that switched off";
    scene.setSettings({{"audio.raceMusicOn", true}});
    const auto ofRace = [&] { return music.title() == "One" || music.title() == "Two"; };
    if (!driveUntil(5.0, here([&] { return ofRace() && visibleItem(root, "musicNotice") != nullptr; })))
        return "the music while driving doesn't play, or isn't said";
    const QString first = music.title();
    QKeyEvent down(QEvent::KeyPress, Qt::Key_K, Qt::NoModifier);
    QCoreApplication::sendEvent(&window_, &down);
    QKeyEvent up(QEvent::KeyRelease, Qt::Key_K, Qt::NoModifier);
    QCoreApplication::sendEvent(&window_, &up);
    if (!driveUntil(3.0, here([&] { return ofRace() && music.title() != first; })))
        return "the key for the next piece does nothing";
    if (!driveUntil(8.0,
                    here([&] { return !music.announced() && visibleItem(root, "musicNotice") == nullptr; })))
        return "the music's notice stays";
    scene.changeSettings(before);
    if (!QDir(music.folder()).removeRecursively())
        return "the self-test's music can't be removed";
    music.refresh();
    return music.tracks().isEmpty() ? nullptr : "music that is gone is still listed";
}

const char* SelfTest::tryMods() {
    SceneControls& scene = window_.scene();
    ModsModel& mods = scene.mods();
    QQuickItem* root = window_.overlay()->root();
    const auto item = [root](const char* name) { return visibleItem(root, name); };
    const auto press = [&](int key) {
        QKeyEvent down(QEvent::KeyPress, key, Qt::NoModifier);
        QCoreApplication::sendEvent(&window_, &down);
        QKeyEvent up(QEvent::KeyRelease, key, Qt::NoModifier);
        QCoreApplication::sendEvent(&window_, &up);
        QCoreApplication::sendPostedEvents();
        window_.overlay()->polish();
    };
    // An import runs on a thread of its own
    const auto finished = [&] {
        for (int i = 0; i < 1000 && !mods.busy().isEmpty(); i++) {
            QThread::msleep(5);
            QCoreApplication::sendPostedEvents();
        }
        window_.overlay()->polish();
        return mods.busy().isEmpty();
    };
    const auto has = [&](const QString& id) {
        return std::ranges::any_of(mods.packages(), [&](const QVariant& p) { return p.toMap()["id"] == id; });
    };
    const PlayerSettings before = scene.settings();
    const auto page = [&](const char* name) {
        QQuickItem* pages = item("modsPages");
        if (pages == nullptr)
            return false;
        pages->forceActiveFocus();
        press(name == std::string_view("installed") ? Qt::Key_Right : Qt::Key_Left);
        return pages->property("value").toString() == name;
    };

    if (item("modsImportArchive") == nullptr || item("modsImportGame") == nullptr ||
        item("package-lcd.self-test") != nullptr)
        return "the Mods panel doesn't open on its ways to import";
    if (!page("installed") || item("modsImportArchive") != nullptr)
        return "the Mods panel's second page doesn't open";
    if (mods.packages().size() != 1 || mods.on() != 1 || !has("lcd.self-test"))
        return "the Mods panel doesn't list the self-test's package";
    QQuickItem* row = item("package-lcd.self-test");
    QQuickItem* toggle = row != nullptr ? visibleItem(row, "packageOn") : nullptr;
    if (toggle == nullptr || visibleItem(row, "packageRemove") != nullptr)
        return "a package of another folder has no switch, or can be removed";
    if (item("modsRestart") != nullptr)
        return "the Mods panel asks for a restart before anything changed";
    toggle->forceActiveFocus();
    press(Qt::Key_Return);
    if (mods.on() != 0 || scene.settings().modsOff != std::vector<std::string>{"lcd.self-test"} ||
        item("modsRestart") == nullptr)
        return "a package switched off isn't kept so, or asks for no restart";
    if (!toggle->hasActiveFocus())
        return "switching a package lost the cursor";
    press(Qt::Key_Return);
    if (mods.on() != 1 || !scene.settings().modsOff.empty())
        return "a package isn't switched on again";

    if (!page("import"))
        return "the Mods panel's first page doesn't come back";
    // A package to import: the self-test's own manifest without its car, under another name
    QTemporaryDir from;
    const QString folder = from.path() + "/new-pack";
    const auto writePackage = [&](const char* version) {
        const QJsonObject track{{"id", "pad"},
                                {"name", "Import Pad"},
                                {"layout", "Full"},
                                {"country", "LibreCorsa"},
                                {"city", "Proving Ground"},
                                {"lengthM", 1800},
                                {"turns", 7},
                                {"direction", "clockwise"},
                                {"data", "track_data.json"}};
        const QJsonObject manifest{{"format", 1},
                                   {"id", "lcd.imported"},
                                   {"name", "Imported"},
                                   {"version", version},
                                   {"credit", QJsonObject{{"author", "Self-test"}, {"license", "CC0 1.0"}}},
                                   {"tracks", QJsonArray{track}}};
        QDir().mkpath(folder);
        QFile file(folder + "/mod.json");
        QFile data(folder + "/track_data.json");
        return file.open(QIODevice::WriteOnly) && file.write(QJsonDocument(manifest).toJson()) > 0 &&
               data.open(QIODevice::WriteOnly) && data.write("{}") > 0;
    };
    for (const char* version : {"1.0", "1.1"}) {
        if (!writePackage(version))
            return "the package to import can't be written";
        item("modsImportFolder")->forceActiveFocus();
        press(Qt::Key_Return);
        if (item("packageShelf") == nullptr)
            return "Import folder didn't open the shelf";
        mods.look(from.path(), "folder");
        window_.overlay()->polish();
        QQuickItem* pack = item("shelf-new-pack");
        if (pack == nullptr)
            return "the shelf doesn't show a package's folder";
        pack->forceActiveFocus();
        press(Qt::Key_Return);
        if (!finished() || !mods.note().isEmpty() || !has("lcd.imported") || item("packageShelf") != nullptr)
            return "a package chosen on the shelf wasn't imported";
        if (mods.packages().last().toMap()["version"] != version)
            return "an imported package isn't the version chosen";
    }
    // Esc goes back from the shelf, not out of the panel
    item("modsImportArchive")->forceActiveFocus();
    press(Qt::Key_Return);
    press(Qt::Key_Escape);
    if (item("packageShelf") != nullptr || !item("modsImportArchive")->hasActiveFocus())
        return "Esc on the shelf didn't go back to the packages";
    mods.importFrom(from.path());
    if (!finished() || mods.note().isEmpty() || item("modsNote") == nullptr)
        return "a folder that is no package was taken, or nothing was said";

    if (const char* problem = tryModFolder(from.path()))
        return problem;
    if (const char* problem = tryConverter())
        return problem;

    // Not to the trash of whoever runs this
    mods.setRemover([](const std::filesystem::path& package) {
        std::error_code error;
        std::filesystem::remove_all(package, error);
        return error ? error.message() : std::string();
    });
    if (!page("installed"))
        return "the Mods panel's second page doesn't open again";
    row = item("package-lcd.imported");
    QQuickItem* away = row != nullptr ? visibleItem(row, "packageRemove") : nullptr;
    if (away == nullptr)
        return "an imported package can't be removed";
    away->forceActiveFocus();
    press(Qt::Key_Return);
    if (!has("lcd.imported"))
        return "a package is removed without asking";
    auto* dialog = root->findChild<QObject*>("modsRemoveDialog");
    if (dialog == nullptr || !dialog->property("visible").toBool())
        return "Remove doesn't ask first";
    QMetaObject::invokeMethod(dialog, "finish", Q_ARG(QVariant, QStringLiteral("confirmed")));
    if (!finished() || has("lcd.imported") || QFileInfo::exists(mods.folder() + "/lcd.imported"))
        return "a package wasn't removed";
    mods.forgetNote();
    scene.changeSettings(before);
    // Back on its entry, as it was found
    if (QQuickItem* entry = item("slimMods"))
        entry->forceActiveFocus();
    return nullptr;
}

const char* SelfTest::tryModFolder(const QString& from) {
    SceneControls& scene = window_.scene();
    ModsModel& mods = scene.mods();
    QQuickItem* root = window_.overlay()->root();
    const auto item = [root](const char* name) { return visibleItem(root, name); };
    const auto finished = [&] {
        for (int i = 0; i < 1000 && !mods.busy().isEmpty(); i++) {
            QThread::msleep(5);
            QCoreApplication::sendPostedEvents();
        }
        window_.overlay()->polish();
        return mods.busy().isEmpty();
    };
    const auto lists = [&](const char* id) {
        return std::ranges::any_of(mods.packages(), [&](const QVariant& p) {
            return p.toMap()["id"].toString() == QLatin1String(id);
        });
    };
    // Its packages are read on a thread, without a word
    const auto soonLists = [&](bool so) {
        for (int i = 0; i < 1000 && lists("lcd.imported") != so; i++) {
            QThread::msleep(5);
            QCoreApplication::sendPostedEvents();
        }
        window_.overlay()->polish();
        return lists("lcd.imported") == so;
    };
    const QString usual = mods.folder();
    if (!mods.usualFolder() || item("modsUsualFolder") != nullptr)
        return "the usual mods folder isn't called so";
    // A package itself, and a place that isn't there
    if (mods.useFolder(from + "/new-pack") || mods.useFolder(from + "/none") || mods.folder() != usual ||
        scene.settings().modFolder || mods.note().isEmpty())
        return "a folder that can't hold packages was taken as the mods folder";
    const QString other = from + "/my mods";
    QDir().mkpath(other);
    item("modsChangeFolder")->forceActiveFocus();
    pressKey(Qt::Key_Return);
    window_.overlay()->polish();
    if (item("packageShelf") == nullptr)
        return "Change doesn't ask for a folder";
    mods.look(other, "place");
    window_.overlay()->polish();
    item("shelfWhole")->forceActiveFocus();
    pressKey(Qt::Key_Return);
    if (!finished() || mods.usualFolder() || scene.settings().modFolder != other.toStdString() ||
        !soonLists(false) || item("packageShelf") != nullptr || !QDir(other).isEmpty())
        return "another mods folder wasn't taken";
    if (item("modsUsualFolder") == nullptr)
        return "there is no way back to the usual mods folder";
    mods.importFrom(from + "/new-pack");
    if (!finished() || !QFileInfo::exists(other + "/lcd.imported/mod.json"))
        return "a package didn't go to the folder chosen";
    item("modsUsualFolder")->forceActiveFocus();
    pressKey(Qt::Key_Return);
    if (!finished() || mods.folder() != usual || scene.settings().modFolder || !soonLists(true))
        return "the usual mods folder didn't come back";
    return nullptr;
}

const char* SelfTest::tryConverter() {
    ModsModel& mods = window_.scene().mods();
    Converter& converter = mods.converter();
    QQuickItem* root = window_.overlay()->root();
    const auto item = [root](const char* name) { return visibleItem(root, name); };
    const auto until = [&](const std::function<bool()>& so) {
        for (int i = 0; i < 2000 && !so(); i++) {
            QThread::msleep(5);
            QCoreApplication::sendPostedEvents();
        }
        window_.overlay()->polish();
        return so();
    };
    // A stand-in for the tools: the one that fetches them writes where a "Node.js" is, which is Python here,
    // and the importer writes a small package, or fails
    const std::filesystem::path place(converterFolder_.path().toStdString());
    const auto write = [](const std::filesystem::path& file, const char* text) {
        std::filesystem::create_directories(file.parent_path());
        std::ofstream(file) << text;
    };
    const std::filesystem::path bundle = place / "bundle";
    write(bundle / "desktop.json", R"({"id": "a", "packages": "b"})");
    write(bundle / "public/tracks/readme.txt", "");
    write(bundle / "prepare.py", R"(import json, os, shutil, sys
tools = sys.argv[1]
print("==> Fetching", flush=True)
print("progress: 50% of it", flush=True)
shutil.copytree(os.path.dirname(os.path.abspath(__file__)), os.path.join(tools, "converter"))
with open(os.path.join(tools, "tools.json"), "w") as f:
    json.dump({"id": "a", "packages": "b", "python": sys.executable, "node": sys.executable}, f)
)");
    write(bundle / "scripts/mods/mod-tool.mjs", R"(import json, os, sys
verb, kind, source, out = sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[sys.argv.index("--out") + 1]
assert verb == "import" and os.environ["LIBRECORSA_PYTHON"] and "PYTHONPATH" not in os.environ
name = os.path.basename(source)
print("==> Reading " + name, flush=True)
if name == "broken":
    print("failed: refused: it is broken")
    sys.exit(1)
if name == "endless":
    import time
    time.sleep(600)
print("warning: it has no sound")
folder = os.path.join(out, "lcd.converted")
os.makedirs(folder)
with open(os.path.join(folder, "track_data.json"), "w") as f:
    f.write("{}")
with open(os.path.join(folder, "imported-from.txt"), "w") as f:
    f.write(name + "\n")
track = {"id": "pad", "name": kind, "layout": " ".join(sys.argv[6:]) or "Full", "country": "LibreCorsa",
         "city": "Proving Ground", "lengthM": 1800, "turns": 7, "direction": "clockwise", "data": "track_data.json"}
with open(os.path.join(folder, "mod.json"), "w") as f:
    json.dump({"format": 1, "id": "lcd.converted", "name": "Converted", "version": "1.0",
               "credit": {"author": "Self-test", "license": "CC0 1.0"}, "tracks": [track]}, f)
)");
    const std::filesystem::path game = place / "game";
    for (const char* name : {"broken", "good", "endless"}) {
        write(game / name / "models.ini", "");
        write(game / name / "ui/ui_track.json",
              name == std::string_view("good") ? R"({"name": "A Good One"})" : "{}");
    }
    write(game / "plain/notes.txt", "");

    converter.setPlaces(std::nullopt, place / "tools");
    item("modsImportGame")->forceActiveFocus();
    pressKey(Qt::Key_Return);
    window_.overlay()->polish();
    if (item("toolsState") == nullptr || item("toolsAct") != nullptr)
        return "a program without a converter doesn't say so";
    converter.setPlaces(bundle, place / "tools");
    converter.look();
    if (!until([&] { return converter.tools() != "looking"; }))
        return "looking for Python didn't end";
    if (item("toolsAct") == nullptr)
        return "the converter's tools can't be fetched from the shelf";
    mods.look(QString::fromStdString(game.string()), "game");
    if (!until([&] { return !mods.shelf()["loading"].toBool(); }) ||
        mods.shelf()["entries"].toList().size() != 4)
        return "another game's circuits weren't found";
    QQuickItem* good = item("shelf-A Good One");
    if (good == nullptr || item("shelf-plain") == nullptr || item("shelf-endless") == nullptr)
        return "the shelf doesn't name another game's circuits";
    good->forceActiveFocus();
    pressKey(Qt::Key_Return);
    if (mods.picked().size() != 1 || item("shelfLines") == nullptr || item("shelfConvert")->isEnabled())
        return "a circuit isn't picked, or is converted without the tools";
    if (converter.tools() == "noPython") {
        std::printf("converter: no Python here, not tried further\n");
        converterStage_ = kConverterStages;
    } else {
        item("toolsAct")->forceActiveFocus();
        pressKey(Qt::Key_Return);
        if (converter.running() != "tools")
            return "Download didn't fetch the converter's tools";
    }
    // Its programs end between frames: the rest is `converterStep`'s
    item("shelfCancel")->forceActiveFocus();
    pressKey(Qt::Key_Return);
    window_.overlay()->polish();
    return item("packageShelf") == nullptr ? nullptr : "Cancel didn't close the shelf";
}

const char* SelfTest::converterStep(int k) {
    ModsModel& mods = window_.scene().mods();
    Converter& converter = mods.converter();
    if (k > 3000)
        return "the converter didn't end";
    const auto pick = [&](const char* name) {
        for (const QVariant& e : mods.shelf()["entries"].toList())
            if (const QVariantMap entry = e.toMap(); entry["path"].toString().endsWith(QLatin1String(name)))
                mods.pick(entry["key"].toString());
    };
    const auto lists = [&] {
        return std::ranges::any_of(mods.packages(), [](const QVariant& p) {
            return p.toMap()["id"] == QStringLiteral("lcd.converted");
        });
    };
    if (converterStage_ == 0) {
        if (!converter.running().isEmpty())
            return nullptr;
        if (converter.tools() != "ready" || !converter.results().isEmpty())
            return "the converter's tools weren't set up";
        // The good one is picked since the shelf
        pick("/broken");
        converter.setLines("quick");
        mods.convertPicked();
        if (converter.running() != "convert" || converter.count() != 2 || !mods.picked().isEmpty())
            return "the circuits picked aren't converted";
        if (mods.useFolder(QDir::tempPath()))
            return "the mods folder changed while something is converted into it";
    } else if (converterStage_ == 1) {
        if (!converter.running().isEmpty() || !mods.busy().isEmpty())
            return nullptr;
        const QVariantList results = converter.results();
        if (results.size() != 2)
            return "the converter doesn't say what became of both circuits";
        const QVariantMap broken = results[0].toMap();
        const QVariantMap good = results[1].toMap();
        if (broken["state"] != "failed" || broken["reason"] != "it is broken")
            return "the converter doesn't say why a circuit failed";
        if (good["state"] != "done" || good["name"] != "A Good One" || good["adds"] != "1 circuit layout" ||
            good["credit"] != "Self-test, licence: CC0 1.0" ||
            good["warnings"].toStringList().value(0) != "it has no sound")
            return "the converter doesn't say what it made";
        // The folder is read again beside the frames
        if (!lists())
            return ++listWaits_ < 200 ? nullptr : "a converted circuit isn't installed";
        QFile made(mods.folder() + "/lcd.converted/mod.json");
        if (!made.open(QIODevice::ReadOnly) || !made.readAll().contains("--no-line-opt"))
            return "the converter wasn't told how long to look for racing lines";
        mods.look(QString::fromStdString(
                      (std::filesystem::path(converterFolder_.path().toStdString()) / "game").string()),
                  "game");
    } else if (converterStage_ == 2) {
        if (mods.shelf()["loading"].toBool())
            return nullptr;
        for (const QVariant& e : mods.shelf()["entries"].toList())
            if (const QVariantMap entry = e.toMap();
                entry["name"] == "A Good One" && !entry["imported"].toBool())
                return "a circuit imported before isn't marked so";
        pick("/endless");
        mods.convertPicked();
    } else if (converterStage_ == 3) {
        if (!converter.log().contains("Reading endless"))
            return nullptr;
        converter.stop();
    } else {
        if (!converter.running().isEmpty())
            return nullptr;
        if (converter.results().size() != 1 || converter.results()[0].toMap()["state"] != "stopped")
            return "Stop didn't stop the converter";
        converter.forget();
        mods.remove("lcd.converted");
    }
    converterStage_++;
    return nullptr;
}

const char* SelfTest::tryReplayBar() {
    SceneControls& scene = window_.scene();
    QQuickItem* root = window_.overlay()->root();
    ReplayPlayer& player = *scene.replay();
    const auto says = [root](const char* name) {
        const QQuickItem* item = visibleItem(root, name);
        return item != nullptr ? item->property("text").toString() : QString();
    };
    replaySeat_ = scene.seatName();
    const auto draw = [&] {
        const std::array<double, 3> place = scene.state().carPlace;
        QCoreApplication::sendPostedEvents();
        return place;
    };
    draw();
    if (visibleItem(root, "replayControls") == nullptr || visibleItem(root, "replayHud") == nullptr)
        return "the replay has no controls, or doesn't show what the car does";
    if (!visibleItem(root, "replayPlay")->hasActiveFocus())
        return "the replay's controls don't start on play";
    if (says("replayClock") != "0.0 s" || says("replayHudCode").isEmpty())
        return "the replay's controls don't say where it is";
    pressKey(Qt::Key_Space);
    if (!player.playing())
        return "Space didn't play the replay";
    pressKey(Qt::Key_Space);
    player.seek(player.start());
    if (player.playing())
        return "Space didn't stop the replay";
    pressKey(Qt::Key_Period);
    const double stepped = player.time() - player.start();
    if (stepped <= 0.0 || stepped > 0.2)
        return "the replay didn't step by a frame";
    pressKey(Qt::Key_Comma);
    if (player.time() != player.start())
        return "the replay didn't step back";
    pressKey(Qt::Key_Right);
    if (player.time() != std::min(player.end(), player.start() + 5.0))
        return "Right didn't go on in the replay";
    pressKey(Qt::Key_Left);
    if (player.time() != player.start())
        return "Left didn't go back in the replay";
    // Down to the speeds, and one of them
    player.setSpeed(1.0);
    pressKey(Qt::Key_Down);
    pressKey(Qt::Key_Return);
    if (player.speed() >= 0.0 || visibleItem(root, "replayPlay")->hasActiveFocus())
        return "the replay's speed can't be chosen with the keys";
    // Another car, its place and its driver's view, and what is said of it
    const std::array<double, 3> mine = draw();
    const QString code = says("replayHudCode");
    const auto* model = static_cast<ReplayModel*>(scene.replayModel());
    const QVariantMap does = model->view();
    pressKey(Qt::Key_Tab);
    const std::array<double, 3> theirs = draw();
    if (says("replayHudCode") == code || says("replayCar") != says("replayHudCode") ||
        std::hypot(theirs[0] - mine[0], theirs[2] - mine[2]) < 1.0)
        return "Tab didn't follow another car";
    if (model->view() == does)
        return "the followed car's HUD shows the player's car";
    // It is heard as the player's own while the replay plays, and the player's among the others
    const std::size_t about = scene.heardCars().count;
    const double heardAt = player.time();
    const double heardSpeed = player.speed();
    player.setSpeed(1.0);
    if (!player.playing())
        player.toggle();
    const std::array<double, 3> listened = draw();
    player.toggle();
    player.setSpeed(heardSpeed);
    player.seek(heardAt);
    if (player.playing())
        player.toggle();
    const HeardCars& heard = scene.heardCars();
    const auto last = std::span(heard.cars).first(heard.count);
    if (heard.count != about || !heard.on ||
        std::ranges::count(last, HeardField::kPlayerId, &HeardCar::id) != 1 ||
        std::ranges::any_of(last, [&](const HeardCar& car) {
            return std::hypot(car.position.x - listened[0], car.position.z - listened[2]) < 1.0;
        }))
        return "the followed car is still heard beside itself, or the player's isn't heard";
    const Vector3 waiting = scene.liveState()->pose.position;
    if (std::hypot(theirs[0] - waiting.x, theirs[2] - waiting.z) < 0.01)
        return "the picture is at the car that waits, not at the followed one";
    // After a jump the camera is behind the car as if it had just come to it
    const auto behind = [&] {
        const std::array<double, 3> car = draw();
        const Vec3 eye = scene.state().camera.position;
        return std::array{eye[0] - car[0], eye[1] - car[1], eye[2] - car[2]};
    };
    scene.setSeatName("chase");
    const double near = behind()[1];
    scene.setSeatName("chase_far");
    if (behind()[1] < near + 0.05)
        return "another view isn't seen while the replay stands";
    scene.setSeatName("chase");
    behind();
    pressKey(Qt::Key_Right);
    const std::array<double, 3> jumped = behind();
    pressKey(Qt::Key_Backtab);
    pressKey(Qt::Key_Tab);
    const std::array<double, 3> fresh = behind();
    if (std::hypot(jumped[0] - fresh[0], jumped[1] - fresh[1], jumped[2] - fresh[2]) > 0.02)
        return "the camera trailed behind a jump in the replay";
    pressKey(Qt::Key_Left);
    scene.setSeatName(replaySeat_);
    pressKey(Qt::Key_Backtab);
    if (draw() != mine || says("replayHudCode") != code)
        return "Shift and Tab didn't go back to the player's car";
    pressKey(Qt::Key_Tab);
    const std::optional<std::string> kept = scene.settings().camera;
    pressKey(Qt::Key_C);
    if (scene.seatName() == replaySeat_ || scene.settings().camera != kept)
        return "the view didn't change in the replay, or was kept";
    // The free camera from its list: the arrows and Space are its own, and it flies while the replay stands
    scene.setSeatName("free");
    const double stands = player.time();
    const Vec3 from = scene.state().camera.position;
    for (const int fly : {Qt::Key_Space, Qt::Key_Right}) {
        QKeyEvent down(QEvent::KeyPress, fly, Qt::NoModifier);
        QCoreApplication::sendEvent(&window_, &down);
    }
    for (int i = 0; i < 10; i++) {
        QThread::msleep(20);
        draw();
    }
    for (const int fly : {Qt::Key_Space, Qt::Key_Right}) {
        QKeyEvent up(QEvent::KeyRelease, fly, Qt::NoModifier);
        QCoreApplication::sendEvent(&window_, &up);
    }
    const Vec3 to = scene.state().camera.position;
    if (player.playing() || player.time() != stands || std::hypot(to[0] - from[0], to[2] - from[2]) < 0.2 ||
        to[1] < from[1] + 0.2F)
        return "the free camera doesn't fly in a replay that stands, or its keys moved the replay";
    pressKey(Qt::Key_F7);
    if (scene.seatName() == "free" || scene.settings().camera != kept)
        return "the free camera wasn't left in the replay, or was kept";
    scene.setSeatName("cockpit");
    if (scene.settings().camera != kept)
        return "a view chosen in the replay was kept";
    const Vec3 eye = scene.state().camera.position;
    if (std::hypot(eye[0] - theirs[0], eye[2] - theirs[2]) > 5.0)
        return "the replay's cockpit isn't the followed car's";
    // Its HUD away and back, and the pill in the bar's place
    scene.setSettings({{"hud.replayHud", false}});
    if (visibleItem(root, "replayHud") != nullptr)
        return "the followed car's HUD can't be hidden";
    scene.setSettings({{"hud.replayHud", true}});
    QMetaObject::invokeMethod(visibleItem(root, "replayHide"), "press");
    if (visibleItem(root, "replayControls") != nullptr || visibleItem(root, "replaySmall") == nullptr)
        return "the replay's controls can't be hidden";
    QMetaObject::invokeMethod(visibleItem(root, "replayShow"), "press");
    if (const char* problem = tryHighlights())
        return problem;
    // Paused as it plays it stands, and goes on from there, while the car still waits
    const auto drivenFor = [&] { return scene.liveState()->times.now; };
    const double waits = drivenFor();
    player.seek(player.start());
    player.setSpeed(0.25);
    if (!player.playing())
        pressKey(Qt::Key_Space);
    pressKey(Qt::Key_Escape);
    const double at = player.time();
    pressKey(Qt::Key_Right);
    for (int i = 0; i < 10; i++) {
        QThread::msleep(20);
        draw();
    }
    if (!scene.replaying() || !scene.paused() || player.time() != at ||
        visibleItem(root, "replayControls") != nullptr || !scene.menuItems().contains("Watch replay"))
        return "pausing left the replay, or it went on, or its controls stayed";
    pressKey(Qt::Key_Escape);
    for (int i = 0; i < 10; i++) {
        QThread::msleep(20);
        draw();
    }
    if (!scene.replaying() || scene.paused() || player.time() <= at || player.time() > at + 0.5 ||
        visibleItem(root, "replayControls") == nullptr)
        return "the replay didn't go on after the pause";
    if (drivenFor() != waits)
        return "the car drove on behind the replay";
    pressKey(Qt::Key_Space);
    return nullptr;
}

const char* SelfTest::tryHighlights() {
    SceneControls& scene = window_.scene();
    QQuickItem* root = window_.overlay()->root();
    ReplayPlayer& player = *scene.replay();
    auto* model = static_cast<ReplayModel*>(scene.replayModel());
    const auto draw = [&] {
        scene.state();
        QCoreApplication::sendPostedEvents();
    };
    model->pretendHighlights({});
    if (visibleItem(root, "replayHighlights") != nullptr)
        return "a replay without highlights has a button for them";
    // One of another car, over 1.1 s after the start, and one of the player's in the rest
    using Kind = ReplayHighlight::Kind;
    model->pretendHighlights(
        {{.time = player.start() - 1.9, .kind = Kind::Overtake, .car = 1, .other = ReplayCar::kPlayer},
         {.time = player.end(), .kind = Kind::Slide, .car = ReplayCar::kPlayer}});
    const QVariantList list = model->highlights();
    const auto says = [&](qsizetype i, const QString& what) {
        const QQuickItem* caption = visibleItem(root, "replayCaption");
        return caption != nullptr &&
               caption->property("text").toString() ==
                   QString("%1/2 · ").arg(i + 1) + list[i].toMap()["car"].toString() + what;
    };
    QQuickItem* button = visibleItem(root, "replayHighlights");
    if (list.size() != 2 || button == nullptr || visibleItem(root, "replayMark1") == nullptr)
        return "the highlights aren't marked on the replay's bar, or can't be played";
    // The second is at the very end of the bar
    const QQuickItem* mark = visibleItem(root, "replayMark1");
    if (std::abs(mark->x() + mark->width() / 2.0 - visibleItem(root, "replayTimeline")->width()) > 1.0)
        return "a highlight's mark isn't at its place on the replay's bar";
    player.seek(player.end());
    button->forceActiveFocus();
    pressKey(Qt::Key_Return);
    if (model->highlight() != 0 || !player.playing() || player.speed() != 1.0 ||
        player.time() > player.start() + 0.3)
        return "the highlights didn't play from before the first one";
    draw();
    if (!says(0, " passes " + list[1].toMap()["car"].toString()))
        return "the replay's bar doesn't say what the highlight is";
    if (visibleItem(root, "replaySkip") == nullptr || !visibleItem(root, "replaySkip")->hasActiveFocus())
        return "the highlights' button left the focus nowhere";
    if (model->car()["code"] != list[0].toMap()["car"])
        return "the highlight's car isn't followed";
    // By itself from one to the next, from where the last one stopped, and to the end
    const double next = player.start() + 1.1;
    player.seek(next - 0.001);
    QThread::msleep(20);
    draw();
    draw();
    if (model->highlight() != 1 || std::abs(player.time() - next) > 0.2 || !player.playing() ||
        !says(1, " slides") || model->car()["code"] != list[1].toMap()["car"])
        return "the next highlight didn't come after the first";
    player.seek(player.end() - 0.001);
    QThread::msleep(20);
    draw();
    if (model->highlight() >= 0 || player.playing())
        return "the highlights didn't stop after the last one";
    if (!visibleItem(root, "replayHighlights")->hasActiveFocus())
        return "the highlights' end left the focus nowhere";
    pressKey(Qt::Key_N);
    if (model->highlight() >= 0 || player.playing())
        return "N does something without the highlights";
    model->playHighlights();
    pressKey(Qt::Key_N);
    if (model->highlight() != 1)
        return "N didn't go on to the next highlight";
    pressKey(Qt::Key_N);
    if (model->highlight() >= 0 || player.playing())
        return "N didn't end the highlights";
    model->playHighlights();
    pressKey(Qt::Key_Right);
    if (model->highlight() >= 0)
        return "looking for another place didn't leave the highlights";
    model->playHighlights();
    QMetaObject::invokeMethod(visibleItem(root, "replayStop"), "clicked");
    if (model->highlight() >= 0 || !player.playing())
        return "the highlights couldn't be left while they play on";
    player.stop();
    draw();
    return nullptr;
}

const char* SelfTest::replayStep(int k) {
    SceneControls& scene = window_.scene();
    QQuickItem* hud = visibleItem(window_.overlay()->root(), "hud");
    ReplayPlayer* player = scene.replay();
    const auto away = [&](const std::array<double, 3>& from) {
        const std::array<double, 3> now = scene.state().carPlace;
        return std::hypot(now[0] - from[0], now[2] - from[2]);
    };
    if (k > 1500)
        return "the replay didn't go on";
    switch (replayStage_) {
    case 0:
        // Until there is enough of it for two highlights
        if (scene.live() && scene.replayLength() < 2.4)
            return nullptr;
        if (!scene.openReplay(true))
            return nullptr;
        if (scene.openReplay(true, true) || !scene.replaying() ||
            scene.replay()->time() != scene.replay()->start())
            return "the replay didn't open at its start";
        // Before any of it was played
        replayedFrom_ = scene.state().carPlace;
        scene.replay()->toggle();
        break;
    case 1: {
        if (player == nullptr)
            return "the replay closed by itself";
        if (player->time() < player->start() + 0.4 && player->playing())
            return nullptr;
        if (away(replayedFrom_) < 0.5)
            return "the car stands still in the replay";
        if (scene.state().frozen || scene.othersMoving() == 0)
            return "the replay stands still while it plays";
        const auto [whole, plainer, far] = window_.renderer()->othersShown();
        if (whole + plainer + far == 0)
            return "the other cars weren't drawn in the replay";
        if (scene.heardCars().count != 3 || !scene.heardCars().on)
            return "the other cars aren't heard in the replay";
        if (hud != nullptr)
            return "the HUD of the car that waits showed over the replay";
        player->setSpeed(-2.0);
        break;
    }
    case 2:
        if (player == nullptr)
            return "the replay closed by itself";
        if (player->playing())
            return nullptr;
        if (player->time() != player->start() || !scene.state().frozen || away(replayedFrom_) > 0.01)
            return "the replay didn't stop at its start";
        if (const char* problem = tryReplayBar())
            return problem;
        break;
    case 3: {
        // The last second of it as a video, by its dialog and with the keys
        ClipModel& clip = scene.clip();
        if (player == nullptr)
            return "the replay closed by itself";
        if (!clip.available())
            break;
        // The dialog lies over the page
        QQuickItem* root = window_.overlay()->root()->window()->contentItem();
        const auto shown = [root](const char* name) { return visibleItem(root, name) != nullptr; };
        if (!clip.opened()) {
            if (!shown("replayClip"))
                return "the replay offers no video";
            clip.useFolder(clipFolder_.path());
            player->seek(player->start() + 1.6);
            clipFrom_ = player->time();
            QMetaObject::invokeMethod(visibleItem(root, "replayClip"), "clicked");
            QCoreApplication::sendPostedEvents();
            return clip.opened() ? nullptr : "the button didn't open the clip's dialog";
        }
        if (clip.stage() == "setup") {
            const QQuickItem* start = visibleItem(root, "clipStart");
            if (start == nullptr || !start->hasActiveFocus())
                return nullptr;
            if (clip.lengths().size() != 1 || scene.fliesCamera())
                return "the clip's dialog doesn't offer the whole of a short replay";
            if (!visibleItem(root, "clipQuality")->property("text").toString().endsWith(" · about 1 MB"))
                return "the clip's dialog doesn't say how large it will be";
            pressKey(Qt::Key_Comma);
            if (player->time() != clipFrom_)
                return "the replay's keys work behind the clip's dialog";
            pressKey(Qt::Key_Return);
            return clip.busy() ? nullptr : "Export didn't start the clip";
        }
        if (clip.busy()) {
            clipSeen_ = clipSeen_ || shown("clipProgress");
            // Its pictures are evenly apart, however long each takes
            const double at = (player->time() - player->start()) * clip.fps();
            if (clip.running() && std::abs(at - std::round(at)) > 1e-4)
                return "the clip's pictures aren't evenly apart";
            // The first one is given up on the way
            if (!clipCancelled_ && clip.running() && clip.progress() > 0.3) {
                clipCancelled_ = true;
                pressKey(Qt::Key_Escape);
                if (clip.opened() || clip.busy() || player->time() != clipFrom_ || player->playing())
                    return "Esc didn't give the clip up, and put the replay back";
            }
            return nullptr;
        }
        const QFileInfo file(clip.folder() + '/' + clip.file());
        if (clip.stage() != "ready" || file.size() < 20'000)
            return "the clip wasn't written";
        // An encoder may miss it by a lot in a second, but not by hundreds of times
        if (static_cast<double>(file.size()) > 4.0 * clip.bytes(1.0))
            return "the clip is far larger than was said";
        if (!clipSeen_ || !shown("clipResult") || !shown("clipFolder"))
            return "the clip's dialog doesn't say how far it is";
        if (player->time() != clipFrom_ || player->playing())
            return "the replay isn't where it was before the clip";
        if (QDir(clipFolder_.path()).entryList(QDir::Files).size() != 1)
            return "a clip that was given up is still there";
        pressKey(Qt::Key_Escape);
        if (visibleItem(root, "clipSheet") != nullptr || !file.exists())
            return "Esc didn't close the clip's dialog";
        player->seek(player->start());
        break;
    }
    case 4:
        // Another car from its driver's eyes, for some frames
        if (player == nullptr)
            return "the replay closed by itself";
        if (++replayDrawn_ < 10)
            return nullptr;
        scene.setSeatName(replaySeat_ == "chase" ? "hood" : "chase");
        pressKey(Qt::Key_T);
        if (scene.replaying() || scene.seatName() != replaySeat_)
            return "the replay's key didn't go back to the driver's own view";
        replayedFrom_ = scene.state().carPlace;
        break;
    case 5: {
        if (hud == nullptr || scene.state().frozen || away(replayedFrom_) < 0.5 ||
            std::abs(scene.liveState()->place.forwards) < 6.0)
            return nullptr;
        // Somebody comes up beside it, and is gone again
        const auto said = [&](std::optional<double> left) {
            scene.pretendBeside(left);
            scene.state();
            return scene.spotterSaid();
        };
        const std::optional<SpotterCall> before = said(2.0);
        scene.setSettings({{"audio.spotter", true}});
        const std::optional<SpotterCall> came = said(2.0);
        const std::optional<SpotterCall> went = said(std::nullopt);
        scene.setSettings({{"audio.spotter", false}});
        if (before || came != SpotterCall::CarLeft || went != SpotterCall::ClearLeft)
            return "the spotter doesn't call a car beside the player's, or does while it is off";
        if (const char* problem = tryMusicOnTrack())
            return problem;
        break;
    }
    case 6: {
        // Drives on from a moment of it
        if (scene.live() && scene.replayLength() < 2.0)
            return nullptr;
        flewBackWith_ = scene.autopilot();
        scene.setAutopilot(true);
        if (!scene.openReplay(true))
            return nullptr;
        ReplayPlayer& at = *scene.replay();
        at.seek(at.start() + 0.8);
        replayedFrom_ = scene.state().carPlace;
        QCoreApplication::sendPostedEvents();
        if (!scene.canFlashback() || visibleItem(window_.overlay()->root(), "replayFlashback") == nullptr)
            return "the replay of a practice drive offers no flashback";
        pressKey(Qt::Key_F);
        if (scene.replaying() || scene.autopilot())
            return "F didn't take the player back to the wheel at the replay's moment";
        replayDrawn_ = 0;
        break;
    }
    case 7:
        // Until the drive has taken it, and a little more is recorded
        if (++replayDrawn_ < 6 || scene.liveState()->times.counts)
            return replayDrawn_ > 300 ? "a flashback's lap still counts" : nullptr;
        if (away(replayedFrom_) > 30.0 || scene.liveState()->autopilot)
            return "the car didn't go back to the replay's moment";
        if (scene.replayLength() > 2.0)
            return "the replay kept what came after the flashback";
        scene.setAutopilot(flewBackWith_);
        break;
    default:
        break;
    }
    replayStage_++;
    return nullptr;
}

const char* SelfTest::contentStep(int k) {
    SceneControls& scene = window_.scene();
    constexpr int kLoadFrames = 2000;
    const int since = k - contentStageAt_;
    const auto next = [&] {
        contentStage_++;
        contentStageAt_ = k;
    };
    const auto shows = [&](const char* car, const char* track) {
        return !scene.loading() && scene.carId() == car && scene.trackId() == track;
    };
    switch (contentStage_) {
    case 0:
        if (scene.carId() != kDefaultCarId || scene.trackId() != kDefaultTrackId)
            return "it didn't start with the default car and circuit";
        if (scene.chooseCar("mod:nowhere/none") || scene.chooseCircuit("nowhere"))
            return "a car or circuit that isn't listed was taken";
        // The livery chosen in the Garage has gone on it since
        if (window_.loadedCar().skin != kDefaultCarSkin || window_.loadedCar().paint.coats.empty())
            return "the livery chosen in the Garage isn't on the car";
        if (scene.chooseSkin(kDefaultCarId, "mod:test.pontiac-1958/none") || scene.chooseSkin(kDefaultCarId, kCopiedCarSkin))
            return "a livery the car doesn't have was taken";
    {
        // Chosen in the browsers, as the player does
        auto* circuits = static_cast<BrowserModel*>(scene.circuitBrowser());
        auto* cars = static_cast<BrowserModel*>(scene.carBrowser());
        const ContentVenue* venue = scene.gameContent()->venueOf(kCopiedTrack);
        if (venue == nullptr)
            return "the circuit browser doesn't list the copied circuit";
        const QString venueId = QString::fromStdString(venue->id);
        circuits->reset();
        circuits->select(venueId);
        if (circuits->detail().value("layoutOptions").toList().size() != 2)
            return "the circuit browser doesn't offer the copied circuit's two layouts";
        circuits->setLayout(venueId, kCopiedTrack);
        if (circuits->detail().value("layoutId") != kCopiedTrack ||
            circuits->detail().value("action").toMap().value("label") != "Load circuit")
            return "the circuit browser doesn't offer the copied layout";
        circuits->toggleFavorite(venueId);
        const bool starred = circuits->cards().value(venueId).toMap().value("favorite").toBool();
        circuits->toggleFavorite(venueId);
        if (!starred || circuits->cards().value(venueId).toMap().value("favorite").toBool())
            return "the circuit browser's star didn't work";
        // While driving: the swap stops the car first
        scene.setLive(true);
        if (!circuits->run(venueId) || !scene.loading())
            return "loading a circuit from the browser didn't load it";
        if (circuits->run(venueId))
            return "the circuit browser loaded a circuit twice";
        // The car browser comes back as it was left, on the same car
        cars->reset();
        cars->setQuery("copy");
        cars->leave(37.0);
        if (cars->open() != 37.0 || cars->query() != "copy")
            return "the car browser didn't open as it was left";
        cars->reset();
        if (cars->open() != -1.0 || !cars->query().isEmpty())
            return "the car browser kept its search over a fresh start";
        // A card picked and left without "Choose car" is taken, but not one stepped back from. Asked for
        // while the circuit loads: it comes after
        QString told;
        const auto listening = QObject::connect(&scene, &SceneControls::carChangedTo, &scene,
                                                [&told](const QString& title) { told = title; });
        cars->pickCard(kCopiedCar);
        cars->stepBack();
        cars->takePick();
        if (!told.isEmpty())
            return "a car stepped back from was taken";
        cars->pickCard(kCopiedCar);
        cars->takePick();
        QObject::disconnect(listening);
        if (!told.endsWith("(copy)"))
            return "a car picked and left without its button wasn't taken";
        if (const char* problem = tryOffers())
            return problem;
        next();
        return nullptr;
    }
    case 1:
        if (!scene.loadProblem().isEmpty())
            return "the chosen car or circuit couldn't be loaded";
        if (!shows(kCopiedCar, kCopiedTrack))
            return since > kLoadFrames ? "the chosen car and circuit weren't shown" : nullptr;
        if (scene.live())
            return "the last car was still driven after the swap";
        if (scene.content().value("circuit").toMap().value("layout") != "Copy" ||
            !scene.content().value("car").toMap().value("title").toString().endsWith("(copy)"))
            return "the title screen doesn't name the chosen car and circuit";
        if (scene.hasRecording())
            return "a recording was offered with another car and circuit";
        if (window_.loadedTrack().model.filename() != std::filesystem::path(kCopiedModel).filename() ||
            window_.loadedTrack().scenery.nodes.empty())
            return "the copied circuit wasn't drawn from its own model";
        if (!static_cast<BrowserModel*>(scene.carBrowser())->cards().value(kCopiedCar).toMap().value("inUse").toBool())
            return "the car browser doesn't show the chosen car in use";
        scene.setLive(true);
        if (!scene.live())
            return "the chosen car couldn't be driven";
        // It came in its first livery, whatever the other car wears; now another, while it is driven
        if (window_.loadedCar().skin == kCopiedCarSkin || !window_.loadedCar().paint.coats.empty())
            return "the chosen car didn't come in its own paint";
        static_cast<BrowserModel*>(scene.carBrowser())->wear(kCopiedCar, kCopiedCarSkin);
        next();
        return nullptr;
    case 2: {
        if (onlineStep_ > 0) {
            bool done = false;
            if (const char* problem = tryOnline(done))
                return problem;
            if (!done)
                return nullptr;
            scene.setLive(false);
            if (!scene.chooseCar(kDefaultCarId))
                return "the first car couldn't be chosen again";
            next();
            return nullptr;
        }
        if (since < 10)
            return nullptr;
        if (const auto stats = scene.driveStats(); !stats || stats->steps == 0)
            return "the chosen car didn't drive";
        if (window_.loadedCar().skin != kCopiedCarSkin)
            return since > kLoadFrames ? "the livery chosen while driving didn't go on the car" : nullptr;
        if (window_.loadedCar().paint.coats.empty() || !scene.live())
            return "the livery chosen while driving changed nothing, or stopped the car";
        // On the model's road, not on the samples' ground below it
        if (const auto state = scene.liveState();
            !state || !window_.loadedTrack().ground ||
            !(std::abs(state->pose.position.y - kCopiedRoadLift) < 0.05))
            return "the chosen car didn't drive on its circuit's model";
        // And meets its walls: the one through its right side has pushed it out to its left
        if (!window_.loadedTrack().walls || window_.loadedTrack().walls->faces().empty())
            return "the copied circuit's walls weren't read from its model";
        if (const auto state = scene.liveState(); !state || !(state->pose.position.z < kCopiedWallZ - 0.6))
            return "the chosen car didn't meet its circuit's walls";
        // Its pit lane has a pit road of its own, laid as ground over the terrain
        if (GroundHit hit; !window_.loadedTrack().ground->at({110.0, kCopiedPitZ}, 5.0, hit) ||
                           window_.loadedTrack().ground->layerName(hit.layer) != "Track_Surface_Pitlane_Road")
            return "the copied circuit's pit lane has no pit road";
        // And the road is drawn where it is driven on: laid on the collider, not left above it
        for (const Mesh& mesh : window_.loadedTrack().scenery.meshes)
            if (mesh.name == "Road_Asphalt")
                for (const MeshPart& part : mesh.parts)
                    for (const Vertex& v : part.vertices)
                        if (!(std::abs(v.position[1] - (kCopiedRoadLift - kCopiedRoadDrawn)) < 1e-4))
                            return "the circuit's drawn road wasn't laid on its ground";
        // With its seam to the terrain filled: a strip from the road's edge down to the terrain, drawn as it
        if (std::ranges::none_of(window_.loadedTrack().scenery.meshes, [](const Mesh& mesh) {
                return mesh.name == "Terrain_seam_fill" && !mesh.parts.front().indices.empty() &&
                       std::ranges::all_of(mesh.parts.front().vertices, [](const Vertex& v) {
                           return v.position[1] < kCopiedRoadLift &&
                                  v.position[1] >= kCopiedRoadLift - kCopiedTerrainBelow - 0.011;
                       });
            }))
            return "the seam between the circuit's drawn road and its terrain wasn't filled";
        // In the terrain's own colours
        for (const Mesh& mesh : window_.loadedTrack().scenery.meshes)
            if (mesh.name.starts_with("Terrain")) {
                const MeshPart& part = mesh.parts.front();
                VertexColour wanted{};
                std::ranges::transform(kCopiedTerrainColour, wanted.begin(),
                                       [](std::uint8_t v) { return static_cast<std::uint16_t>(v * 257); });
                if (part.colours.size() != part.vertices.size() ||
                    std::ranges::count(part.colours, wanted) != std::ssize(part.colours))
                    return "the circuit's terrain or its strip lost its vertices' colours";
            }
        // Beside it stand the trees of its scenery's file, in both tiles, and throw shadows
        if (window_.loadedTrack().beside.size() != 1 ||
            window_.loadedTrack().beside.front().tiles.size() != 2)
            return "the copied circuit's scenery wasn't read";
        if (const auto [shown, casting] = window_.renderer()->sceneryShown(); shown < 12 || casting < 12)
            return "the copied circuit's trees weren't drawn, or without shadows";
        if (pitFrames_ == 0) {
            if (const char* problem = tryDamage())
                return problem;
            if (const char* problem = tryPits())
                return problem;
            // The marshals' light over its two triangles, only while a flag is out
            const auto lit = [&](std::size_t pieces) {
                return soon([&] { return scene.state().pitMarks.size() == scene.pitPaint() + pieces; });
            };
            if (scene.postFlags().count() != 1 || !lit(0))
                return "the circuit's marshals have no light, or it shines without a flag";
            scene.setShownFlag(PostFlag::Yellow);
            if (!lit(2))
                return "the marshals' light doesn't show a flag";
        }
        // The guide and the box drawn for a while
        if (pitFrames_++ < 10)
            return nullptr;
        scene.setShownFlag({});
        // Then the other players: above, from the next picture on
        bool done = false;
        return tryOnline(done);
    }
    case 3:
        if (!scene.loadProblem().isEmpty())
            return "the first car couldn't be loaded again";
        if (!shows(kDefaultCarId, kCopiedTrack))
            return since > kLoadFrames ? "the first car didn't come back" : nullptr;
        // Loaded in the livery it was left in
        if (window_.loadedCar().skin != kDefaultCarSkin || window_.loadedCar().paint.coats.empty())
            return "the first car didn't come back in the livery chosen for it";
        // Its recording was made on the other circuit
        if (scene.hasRecording())
            return "a recording was offered on another circuit";
        if (!scene.chooseCircuit(kDefaultTrackId))
            return "the first circuit couldn't be chosen again";
        next();
        return nullptr;
    case 4:
        if (!scene.loadProblem().isEmpty())
            return "the first car or circuit couldn't be loaded again";
        if (!shows(kDefaultCarId, kDefaultTrackId))
            return since > kLoadFrames ? "the first car and circuit didn't come back" : nullptr;
        if (scene.content().value("circuit").toMap().value("layout") != "Full loop")
            return "the title screen doesn't name the first circuit again";
        if (!window_.loadedTrack().model.empty())
            return "the first circuit wasn't drawn from its samples again";
        std::printf("content: two cars and circuits swapped, %d frames\n", k);
        if (const char* problem = askForRace())
            return problem;
        next();
        return nullptr;
    case 5:
        if (!scene.loadProblem().isEmpty())
            return "a race's cars couldn't be loaded";
        if (!scene.racing())
            return since > kLoadFrames ? "the race never started" : nullptr;
        if (const char* problem = tryRace())
            return problem;
        // Another, rolling
        scene.setSettings(
            {{"race.startMode", "rolling"}, {"race.launch", "assisted"}, {"autoGearbox", true}});
        scene.startRace();
        next();
        return nullptr;
    case 6:
        if (!scene.racing())
            return since > kLoadFrames ? "the rolling race never started" : nullptr;
        if (const char* problem = tryRollingStart())
            return problem;
        // Another, with a grid to qualify for
        scene.setSettings({{"race.startMode", "standing"}, {"race.qualifying", 5.0}});
        scene.startRace();
        next();
        return nullptr;
    case 7:
        if (!scene.qualifying())
            return since > kLoadFrames ? "qualifying never started" : nullptr;
        if (const char* problem = tryQualifying())
            return problem;
        // The next drive is alone again
        scene.setSettings({{"race.qualifying", 0.0}});
        scene.drive();
        next();
        return nullptr;
    case 8:
        if (since < 5)
            return nullptr;
        if (!scene.live() || scene.racing() || scene.liveState()->race || scene.othersMoving() > 0)
            return "a race's cars stayed for the drive after it";
        scene.toTitle();
        if (!scene.chooseCircuit(kCopiedTrack))
            return "a circuit couldn't be chosen after a race";
        next();
        return nullptr;
    case 9:
        if (!shows(kDefaultCarId, kCopiedTrack))
            return since > kLoadFrames ? "the circuit chosen after a race didn't come" : nullptr;
        if (const char* problem = askForRound())
            return problem;
        next();
        return nullptr;
    case 10:
        if (!scene.careers().trouble().isEmpty())
            return "a career's round couldn't be loaded";
        if (!scene.racing())
            return since > kLoadFrames ? "a career's round never started" : nullptr;
        if (const char* problem = tryRound())
            return problem;
        next();
        return nullptr;
    case 11:
        // The player's own car comes back, the circuit stays
        if (!shows(kDefaultCarId, kDefaultTrackId))
            return since > kLoadFrames ? "the player's car didn't come back after a career's round" : nullptr;
        if (const PlayerSettings& kept = scene.settings();
            kept.car == kCopiedCar || kept.track == kDefaultTrackId ||
            std::ranges::find(kept.library.recentCars, kCopiedCar) != kept.library.recentCars.end())
            return "a career's car or circuit was kept as the player's choice";
        scene.careers().race();
        next();
        return nullptr;
    case 12:
        if (!scene.racing())
            return since > kLoadFrames ? "a career's round never started again" : nullptr;
        if (const char* problem = tryRoundsEnd())
            return problem;
        next();
        return nullptr;
    case 13:
        if (!shows(kDefaultCarId, kDefaultTrackId))
            return since > kLoadFrames ? "the player's car didn't come back after a career's result"
                                       : nullptr;
        scene.careers().testDay();
        next();
        return nullptr;
    case 14:
        if (!scene.live())
            return since > kLoadFrames ? "a test day never started" : nullptr;
        if (const char* problem = tryTestDay())
            return problem;
        next();
        return nullptr;
    default:
        if (!shows(kDefaultCarId, kDefaultTrackId))
            return since > kLoadFrames ? "the player's car didn't come back after a test day" : nullptr;
        scene.careers().useFolder(std::nullopt);
        contentDone_ = true;
        return nullptr;
    }
}

const char* SelfTest::askForRound() {
    SceneControls& scene = window_.scene();
    CareerModel& careers = scene.careers();
    QQuickItem* root = window_.overlay()->root()->window()->contentItem();
    scene.useSettings(
        SettingsFile(std::filesystem::path(careerFolder_.path().toStdString()) / "settings.json"));
    careers.useFolder(careerFolder_.path().toStdString());
    if (!careers.begin(0, careers.starts(0).first().toMap().value("id").toString()) || !careers.startSeason())
        return "a career's season couldn't be started";
    const career::Season& season = *careers.save().careers.front().season;
    careers.changeRace({{"qualifying", 0}, {"adaptive", true}});
    if (careers.career().value("drivable").toBool())
        return "a round can be driven without its car and circuit";
    QJsonObject circuits;
    for (const std::string& circuit : season.settings.circuits)
        circuits[QString::fromStdString(circuit)] = kDefaultTrackId;
    const QJsonObject others{{"cars", QJsonObject{{QString::fromStdString(season.settings.car), kCopiedCar}}},
                             {"circuits", circuits}};
    if (!scene.standInCareers(QJsonDocument(others).toJson().toStdString()).empty() ||
        !careers.career().value("drivable").toBool())
        return "a round can't be driven with others in the places of its car and circuit";
    careers.askScreen();
    if (!soon([&] { return visibleItem(root, "careerRace") != nullptr; }))
        return "the career's screen doesn't show its next round";
    QMetaObject::invokeMethod(visibleItem(root, "careerRace"), "press");
    if (!careers.loading() || !scene.loading() ||
        visibleItem(root, "careerRace")->property("text") != "Loading…")
        return "a round didn't load its car and circuit";
    return nullptr;
}

const char* SelfTest::tryPreRace() {
    SceneControls& scene = window_.scene();
    ShowModel& show = *scene.preRaceShow();
    QQuickItem* root = window_.overlay()->root();
    const auto scenes = [&](const char* name) { return soon([&] { return show.scene() == name; }); };
    const auto text = [&](const char* name) {
        const QQuickItem* item = visibleItem(root, name);
        return item != nullptr ? item->property("text").toString() : QString();
    };
    const auto pad = [&](std::initializer_list<std::size_t> buttons) {
        PadReading reading;
        for (const std::size_t button : buttons)
            reading.buttons[button] = true;
        scene.setGamepad(reading);
        scene.state();
    };
    if (!scenes("title") || !soon([&] { return !text("showTitle").isEmpty(); }))
        return "a round has no show before it";
    const career::Season& season = *scene.careers().save().careers.front().season;
    if (!show.roundLine().endsWith(QStringLiteral("Round 1 of %1").arg(season.rounds.size())) ||
        show.card().value("ribbon") != show.roundLine())
        return "the show doesn't say which round it is";
    // The drive waits under it, and nothing of it shows
    const std::uint64_t steps = scene.liveState()->steps;
    if (!soon([frames = 0]() mutable { return ++frames > 20; }) || scene.liveState()->steps != steps)
        return "the drive goes on under the show";
    const double stood = scene.liveState()->place.s;
    const int lit = scene.liveState()->race->lights;
    if (visibleItem(root, "hudRaceLap") != nullptr || visibleItem(root, "startLights") != nullptr ||
        scene.canReplay() || !scene.takesKeys())
        return "the HUD stays under the show, or its keys are another's";
    // Only its own keys do anything
    pressKey(Qt::Key_W);
    pressKey(Qt::Key_C);
    if (show.scene() != "title" || scene.paused())
        return "a key of the car's goes on with the show";
    pressKey(Qt::Key_Escape);
    const double stands = show.time();
    if (!scene.paused() || visibleItem(root, "showTitle") != nullptr ||
        !soon([&, frames = 0]() mutable { return ++frames > 20; }) || show.time() != stands)
        return "the show doesn't stand still in a pause";
    pressKey(Qt::Key_Escape);
    if (scene.paused() || !soon([&] { return show.time() > stands; }))
        return "the show doesn't go on after a pause";
    pressKey(Qt::Key_Space);
    if (!scenes("circuit") || !soon([&] { return visibleItem(root, "circuitStage") != nullptr; }) ||
        !soon([&] { return !text("showSpec").isEmpty(); }))
        return "the show doesn't draw the circuit";
    show.next();
    if (!scenes("aerial") || !soon([&] { return !text("showFact").isEmpty(); }))
        return "the show doesn't fly over the circuit";
    const Vec3 above = scene.state().camera.position;
    if (above[1] < scene.state().car.front()[13] + 5.0F)
        return "the show's flight isn't from the air";
    if (show.card().value("items").toList().size() != 6 || !show.card().value("standings").toList().isEmpty())
        return "the show's weather isn't whole, or the first round has a championship already";
    show.next();
    if (!scenes("tyres") || !soon([&] { return visibleItem(root, "showFitted") != nullptr; }))
        return "the show doesn't have the tyres";
    show.next();
    if (!scenes("gridIntro"))
        return "the show doesn't come to the grid";
    show.next();
    if (!scenes("gridPair") || !soon([&] { return visibleItem(root, "showGridName") != nullptr; }))
        return "the show doesn't go down the grid";
    // From its end, where the player stands, by the careers' names
    const QVariantList cards = show.card().value("cards").toList();
    if (cards.isEmpty() || !cards.last().toMap().value("player").toBool() ||
        cards.last().toMap().value("place").toInt() != season.race.grid ||
        text("showGridName") != cards.first().toMap().value("last").toString() ||
        (cards.size() > 1 && cards.first().toMap().value("first").toString().isEmpty()))
        return "the show's grid isn't the race's";
    // A gamepad: its menu pauses, two presses soon after each other pass over the rest, and one there starts
    scene.setGamepad(PadReading{});
    scene.state();
    pad({9});
    if (!scene.paused())
        return "the gamepad's menu doesn't pause the show";
    pad({});
    pad({9});
    pad({});
    if (scene.paused())
        return "the gamepad's menu doesn't let the show go on";
    pad({2});
    pad({});
    pad({2});
    pad({});
    if (!scenes("ready") || !soon([&] { return visibleItem(root, "showGo") != nullptr; }))
        return "two presses don't pass over the show";
    if (std::abs(scene.liveState()->place.s - stood) > 0.01 || scene.liveState()->race->lights != lit)
        return "the race went on under the show";
    scene.setGamepad(std::nullopt);
    pressKey(Qt::Key_Return);
    if (show.playing() || !soon([&] { return visibleItem(root, "hudRaceLap") != nullptr; }) ||
        visibleItem(root, "showGo") != nullptr)
        return "Enter doesn't start the race from the show";
    if (scene.paused())
        return "the drive still waits after the show";
    return nullptr;
}

const char* SelfTest::tryRound() {
    SceneControls& scene = window_.scene();
    CareerModel& careers = scene.careers();
    QQuickItem* root = window_.overlay()->root()->window()->contentItem();
    const auto season = [&]() -> const career::Season& { return *careers.save().careers.front().season; };
    if (scene.carId() != kCopiedCar || scene.trackId() != kDefaultTrackId)
        return "a career's round isn't in its car, on its circuit";
    if (season().racing != 0)
        return "a round under way isn't kept as such";
    if (!soon([&] { return visibleItem(root, "careerScreen") == nullptr; }))
        return "the career's screen stayed over its round";
    if (const char* problem = tryPreRace())
        return problem;
    if (!driveUntil(20.0, [](const DriveState& car) { return car.race && car.race->lights > 0; }))
        return "a round's lights didn't come on";
    const RaceState& race = *scene.liveState()->race;
    if (static_cast<int>(race.order.size()) != season().race.grid || !race.order.back().player ||
        !race.laps || *race.laps < 3)
        return "a round isn't raced on its own terms";
    // Its rivals, not the regular drivers
    const auto* model = static_cast<RaceModel*>(scene.race());
    const QString first = model->order().first().toMap().value("code").toString();
    if (std::ranges::none_of(careers.save().careers.front().rivals, [&](const career::Rival& it) {
            return it.code == first.toStdString() || it.otherCode == first.toStdString();
        }))
        return "a round isn't raced against the career's rivals";
    if (scene.canFlashback())
        return "a round can be driven again from a moment of it";
    if (!driveUntil(20.0, [](const DriveState& car) { return car.race->phase == RaceState::Phase::Racing; }))
        return "a round didn't start";

    // Its place in the championship beside the menu, which has nothing of the round's terms
    pressKey(Qt::Key_Escape);
    const QQuickItem* panel = nullptr;
    if (!soon([&] { return (panel = visibleItem(root, "careerPausePanel")) != nullptr; }) ||
        visibleItem(root, "careerPauseTitle")->property("text").toString().left(10) != "Round 1 of")
        return "a round's pause doesn't show the championship";
    if (scene.menuItems().contains("Race settings") || scene.menuItems().contains("Conditions") ||
        scene.menuItems().last() != "Back to career" || scene.menuItems()[1] != "Restart race")
        return "a round's pause menu isn't a round's";
    pressKey(Qt::Key_Escape);

    // Once more for a mulligan, and never without a question
    const int mulligans = season().settings.mulligans;
    const auto* card = window_.overlay()->root()->findChild<QObject*>("restartCard");
    pressKey(Qt::Key_Backspace);
    if (!scene.paused() || !soon([&] { return card->property("opened").toBool(); }) ||
        season().mulligansUsed != 0)
        return "restarting a round didn't ask first";
    if (!card->property("text").toString().endsWith(
            QStringLiteral("Uses a mulligan: %1 left.").arg(mulligans)))
        return "restarting a round doesn't say what it costs";
    pressKey(Qt::Key_Right);
    pressKey(Qt::Key_Return);
    if (!soon([&] { return !card->property("visible").toBool(); }) || scene.paused() ||
        season().mulligansUsed != 1 || season().racing != 0)
        return "a round raced again took no mulligan";
    if (!driveUntil(20.0, [](const DriveState& car) { return car.race && car.race->lights > 0; }))
        return "a round didn't start again";
    if (scene.preRaceShow()->playing())
        return "a round raced again has its show again";

    // Left half way: it has to be settled, here with another mulligan
    scene.toTitle();
    const bool more = mulligans > 1;
    const char* way = more ? "careerMulligan" : "careerRetire";
    if (!soon([&] { return visibleItem(root, way) != nullptr; }))
        return "a round left half way isn't asked about";
    if (season().racing != 0)
        return "a round left half way was settled by itself";
    careers.settle(more);
    if (more && (season().mulligansUsed != 2 || season().nextRound() != 0))
        return "a round left half way can't be raced again";
    return nullptr;
}

const char* SelfTest::tryRoundsEnd() {
    SceneControls& scene = window_.scene();
    CareerModel& careers = scene.careers();
    QQuickItem* root = window_.overlay()->root()->window()->contentItem();
    const auto season = [&]() -> const career::Season& { return *careers.save().careers.front().season; };
    const int round = season().nextRound().value_or(-1);
    // Whoever doesn't want the show has none; it isn't there later, either
    scene.setSettings({{"hud.preRaceShow", false}});
    if (!driveUntil(20.0, [](const DriveState& car) { return car.race && car.race->lights > 0; }) ||
        scene.preRaceShow()->playing())
        return "a round has its show though it is switched off";
    scene.setSettings({{"hud.preRaceShow", true}});
    if (!driveUntil(30.0, [](const DriveState& car) {
            return car.race && car.race->phase == RaceState::Phase::Racing;
        }))
        return "a round's race didn't start";
    const DriverProfile& rival = scene.driverOf(0);
    if (std::ranges::none_of(careers.save().careers.front().rivals, [&](const career::Rival& it) {
            return it.codeAgainst(scene.settings().driverCode) == rival.code && it.pace() == rival.pace &&
                   it.consistency == rival.steadiness;
        }))
        return "a round's rivals don't drive as they are";
    if (!scene.openReplay())
        return "a round's race couldn't be watched again";
    if (scene.canFlashback())
        return "a round can go on from a moment of its replay";
    scene.closeReplay();
    // As if it were over: the player second, and the results still open
    auto over = std::make_shared<RaceState>(*scene.liveState()->race);
    const std::size_t player = over->order.size() - 1;
    for (std::size_t place = 0; place < over->order.size(); place++) {
        const std::size_t car = place == 1 ? player : place > 1 ? place - 1 : place;
        const auto behind = static_cast<double>(place);
        over->results.push_back({.car = car,
                                 .player = car == player,
                                 .time = 300.0 + behind,
                                 .gap = place > 0 ? std::optional(behind) : std::nullopt,
                                 .laps = *over->laps,
                                 .best = 80000.0 + behind});
    }
    over->phase = RaceState::Phase::Finished;
    over->position = 2;
    auto open = std::make_shared<RaceState>(*over);
    open->closed = false;
    open->results.back().time.reset();
    scene.pretendRace(open);
    scene.state();
    if (season().rounds[static_cast<std::size_t>(round)] || !scene.careerRound().value("restarts").toBool())
        return "a round's result was filed while others still drive";
    over->closed = true;
    scene.pretendRace(over);
    scene.state();
    const auto& filed = season().rounds[static_cast<std::size_t>(round)];
    if (!filed || season().racing)
        return "a round's result wasn't filed";
    if (scene.careerRound().value("restarts").toBool() || scene.menuItems().contains("Restart race"))
        return "a round with its result can be raced again from the car";

    // The championship on its podium
    const auto* show = static_cast<RaceShow*>(scene.raceShow());
    if (!soon([&] { return show->podiumStage() == "cars"; }))
        return "a round has no podium";
    pressKey(Qt::Key_Space);
    if (!soon([&] { return visibleItem(root, "podiumChampionship") != nullptr; }))
        return "a round's podium doesn't show the championship";
    if (show->board().value("championship").toMap().value("scored") != "+18 pts")
        return "a round's podium doesn't say what it scored";
    // Who they are, by their own names
    const QQuickItem* named = nullptr;
    if (!soon([&] { return (named = visibleItem(root, "podiumBug")) != nullptr; }) ||
        named->property("text").toString() != scene.preRaceShow()->roundLine())
        return "a round's podium doesn't say which round it is";
    if (!soon([&] { return visibleItem(root, "podiumNumber") != nullptr; }) ||
        show->board().value("podium").toList().first().toMap().value("first").toString().isEmpty())
        return "a round's podium doesn't name its drivers";
    QQuickItem* go = nullptr;
    if (!soon([&] { return (go = visibleItem(root, "podiumContinue")) != nullptr; }))
        return "a round's podium has no button to go on";
    QMetaObject::invokeMethod(go, "press");
    // Its page, which a race that only pretends to be over doesn't open
    const auto* page = window_.overlay()->root()->findChild<QQuickItem*>("raceResults");
    if (page->property("restarts").toBool())
        return "a round's result offers its race again";
    scene.toTitle();
    scene.pretendRace(nullptr);
    if (!soon([&] { return visibleItem(root, "careerAdvance") != nullptr; }))
        return "the career doesn't say what a round did to it";
    careers.closeSummary();
    if (season().nextRound() != round + 1)
        return "the season didn't go on to its next round";
    return nullptr;
}

const char* SelfTest::tryTestDay() {
    SceneControls& scene = window_.scene();
    CareerModel& careers = scene.careers();
    QQuickItem* root = window_.overlay()->root()->window()->contentItem();
    if (scene.racing() || scene.carId() != kCopiedCar || !scene.careerRound().value("driven").toBool() ||
        scene.careerRound().contains("title"))
        return "a test day isn't alone in the season's car";
    ShowModel& before = *scene.preRaceShow();
    if (!soon([&] { return before.scene() == "title" && visibleItem(root, "showTitle") != nullptr; }) ||
        before.card().value("heading") != "Test day")
        return "a test day has no show before it";
    for (const char* scenes : {"circuit", "aerial", "tyres", "car"}) {
        before.next();
        if (before.scene() != scenes)
            return "a test day's show isn't about its car";
    }
    if (!soon([&] { return visibleItem(root, "showCar") != nullptr; }) ||
        before.card().value("specs").toList().size() != 4)
        return "a test day's show doesn't say what its car is";
    // It is worked out meanwhile
    if (!driveUntil(60.0, [](const DriveState& car) { return car.usualLap.has_value(); }) ||
        !soon([&] { return before.card().value("target").toString().startsWith("Target "); }))
        return "a test day's show doesn't say which lap to beat";
    before.skip();
    QQuickItem* go = nullptr;
    if (!soon([&] { return (go = visibleItem(root, "showGo")) != nullptr; }))
        return "a test day's show has no button to start";
    QMetaObject::invokeMethod(go, "clicked");
    if (before.playing() || !soon([&] { return visibleItem(root, "calibrationChip") != nullptr; }))
        return "a test day doesn't say how far it is";
    if (!driveUntil(60.0, [](const DriveState& car) { return car.usualLap.has_value(); }))
        return "a test day never knew its lap to beat";
    scene.state();
    if (scene.menuItems().contains("Conditions") || scene.menuItems().last() != "Back to career")
        return "a test day's pause menu isn't a test day's";
    scene.toTitle();
    if (!soon([&] { return visibleItem(root, "careerTestDay") != nullptr; }) ||
        careers.save().careers.empty())
        return "a test day didn't lead back to the career";
    if (visibleItem(root, "calibrationChip") != nullptr)
        return "a test day's progress stayed on the screen";
    pressKey(Qt::Key_Escape);
    pressKey(Qt::Key_Escape);
    if (!soon([&] { return visibleItem(root, "careerScreen") == nullptr; }))
        return "Esc didn't close the career's screen after a test day";
    return nullptr;
}

const char* SelfTest::askForRace() {
    SceneControls& scene = window_.scene();
    scene.toTitle();
    scene.setSettings({{"race.opponents", 3.0},
                       {"race.laps", 1.0},
                       {"race.grid", "back"},
                       {"race.damage", "off"},
                       {"race.fuelUse", true},
                       {"race.pitStops", 1.0},
                       {"race.startMode", "standing"},
                       {"race.launch", "manual"},
                       {"autoGearbox", false}});
    if (scene.raceGrid().size() != 4 || !scene.raceGrid().last().toMap().value("player").toBool())
        return "the race's grid isn't as its settings have it";
    auto* title = window_.overlay()->root()->findChild<QQuickItem*>("titleScreen");
    QMetaObject::invokeMethod(title, "openPanel", Q_ARG(QVariant, QStringLiteral("race")));
    QQuickItem* stops = shownItem(title, "control-pitStops");
    if (stops == nullptr || stops->property("value").toString() != "1")
        return "the race's panel doesn't say how many stops it asks for";
    QQuickItem* start = shownItem(title, "startRace");
    if (start == nullptr)
        return "the race's panel has no start";
    QMetaObject::invokeMethod(start, "press");
    if (!scene.raceWaits() || !scene.loading())
        return "the race didn't wait for its cars";
    return nullptr;
}

const char* SelfTest::tryRace() {
    SceneControls& scene = window_.scene();
    const auto phase = [](const DriveState& car) { return car.race->phase; };
    if (scene.title() || scene.raceWaits())
        return "the title screen stayed for the race";
    if (!driveUntil(20.0, [](const DriveState& car) { return car.race && car.race->lights == 5; }))
        return "the race's lights didn't come on";
    const std::vector<RaceState::Standing> grid = scene.liveState()->race->order;
    if (grid.size() != 4 || !grid.back().player || phase(*scene.liveState()) != RaceState::Phase::Lights)
        return "the race's grid isn't as asked for";
    scene.state();
    const auto* board = window_.overlay()->root()->findChild<QQuickItem*>("raceBoard");
    const QQuickItem* lights = board != nullptr ? board->findChild<QQuickItem*>("startLights") : nullptr;
    if (lights == nullptr || !lights->isVisible())
        return "the race's lights aren't shown";
    if (!showsOfRace("launchCue") || !showsOfRace("launchClutch") || showsOfRace("jumpStart") ||
        showsOfRace("holdThrottle"))
        return "what to do before a start by the clutch isn't shown";
    if (const char* problem = tryRaceScreens())
        return problem;
    if (!driveUntil(10.0, [&](const DriveState& car) { return phase(car) == RaceState::Phase::Racing; }) ||
        !driveUntil(10.0, [&](const DriveState&) { return scene.othersMoving() == 3; }))
        return "the race didn't start";
    scene.state();
    if (lights->isVisible())
        return "the race's lights stayed";
    if (const char* problem = tryCarsAbout())
        return problem;
    if (const char* problem = tryPodium())
        return problem;
    // The same race from its lights
    if (const char* problem = tryRaceMenu())
        return problem;
    if (!driveUntil(20.0, [&](const DriveState& car) {
            return car.race && phase(car) == RaceState::Phase::Lights && car.race->lights == 5;
        }))
        return "the race didn't start again";
    for (std::size_t i = 0; i < grid.size(); i++)
        if (scene.liveState()->race->order[i].car != grid[i].car)
            return "the race started again on another grid";
    if (const char* problem = tryRaceResult())
        return problem;
    if (scene.live() || scene.racing())
        return "the race went on after it was left";
    return nullptr;
}

void SelfTest::pressKey(int which) {
    for (const auto type : {QEvent::KeyPress, QEvent::KeyRelease}) {
        QKeyEvent event(type, which, Qt::NoModifier);
        QCoreApplication::sendEvent(&window_, &event);
    }
    window_.scene().state();
}

bool SelfTest::soon(const std::function<bool()>& so) {
    for (int i = 0; i < 500; i++) {
        window_.scene().state();
        QCoreApplication::processEvents();
        if (so())
            return true;
        QThread::msleep(10);
    }
    return false;
}

const char* SelfTest::tryRaceScreens() {
    SceneControls& scene = window_.scene();
    QQuickItem* root = window_.overlay()->root();
    const auto text = [&](const char* name) {
        const QQuickItem* item = visibleItem(root, name);
        return item != nullptr ? item->property("text").toString() : QString();
    };
    const auto* race = static_cast<RaceModel*>(scene.race());
    auto* hud = static_cast<HudModel*>(scene.hud());
    if (text("hudRaceLap") != "1 lap" || visibleItem(root, "hudOrderHeader") != nullptr)
        return "the HUD doesn't say that it is a race";
    const QVariantList order = race->order();
    const QVariantMap last = order.isEmpty() ? QVariantMap() : order.last().toMap();
    if (order.size() != 4 || race->orderBroken() || !last.value("player").toBool() ||
        last.value("position").toInt() != 4 || last.value("code").toString().size() != 3 ||
        visibleItem(root, "hudOrderRow") == nullptr)
        return "the HUD doesn't show the race's order";
    if (hud->mapCars().size() != 3 || hud->mapPlace() != 4 || visibleItem(root, "hudMapPlayer") == nullptr)
        return "the map doesn't show the race's cars";
    if (hud->limitsFoot().value("count").toString() != "0/5" || text("hudLimitsCount") != "0/5" ||
        !hud->limits().isEmpty() || !race->call().isEmpty())
        return "the HUD doesn't count the track limits";
    if (const char* problem = tryRaceNotices())
        return problem;
    // The in-car menu's two sheets of a race
    auto* mfd = static_cast<MfdModel*>(scene.mfd());
    const PlayerSettings before = scene.settings();
    mfd->showTab("info");
    mfd->showSheet("rel");
    if (!soon([&] { return visibleItem(root, "mfdNear") != nullptr; }) ||
        mfd->relative().value("rows").toList().size() != 4)
        return "the in-car menu doesn't show who is near";
    mfd->showSheet("stnd");
    if (!soon([&] { return visibleItem(root, "mfdStanding") != nullptr; }) ||
        mfd->standings().value("rows").toList().size() != 4 || text("mfdRange").isEmpty())
        return "the in-car menu doesn't show the race's standings";
    scene.changeSettings(before);
    // The order in the layouts with tables of their own
    struct Table {
        const char* layout;
        const char* row;
        int rows;
    };
    for (const Table& table :
         {Table{"racing-line", "racingLineRow", 4}, Table{"endurance", "enduranceRow", 4},
          Table{"touring", "gtRow", 4}, Table{"formula", "f1Row", 4}, Table{"gt-sim", "accRow", 7},
          Table{"tinypedal", "tinyNear", 4}, Table{"irdashies", "irOrder", 4},
          Table{"racevision", "visionOrder", 4}, Table{"racevision", "visionNear", 4},
          Table{"h2h", "h2hAhead", 1}, Table{"retro", "retroRow", 4}, Table{"blocks", "blocksRow", 4},
          Table{"grand-prix", "grandPrixRow", 4}, Table{"pit-wall", "pitWallRow", 4}}) {
        scene.setSettings({{"hud.preset", table.layout}});
        const auto drawn = [&] {
            int count = 0;
            std::vector<QQuickItem*> left{root};
            while (!left.empty()) {
                QQuickItem* item = left.back();
                left.pop_back();
                if (!item->isVisible())
                    continue;
                count += item->objectName() == table.row ? 1 : 0;
                for (QQuickItem* child : item->childItems())
                    left.push_back(child);
            }
            return count;
        };
        if (!soon([&] { return drawn() == table.rows; }))
            return "a layout with tables doesn't show the race's order";
        const QLatin1String layout(table.layout);
        if ((layout == QLatin1String("touring") && text("gtPlace") != "4") ||
            (layout == QLatin1String("formula") && text("f1Place") != "4") ||
            (layout == QLatin1String("gt-sim") && text("accPlace") != "P4"))
            return "a game's layout doesn't show the player's place";
        // The player is last: a car ahead, none behind
        const QVariantMap duel = hud->otherModel().duel();
        if (layout == QLatin1String("h2h") &&
            (duel["place"].toInt() != 4 || duel["ahead"].toMap()["place"].toInt() != 3 ||
             !duel["behind"].toMap().isEmpty()))
            return "Head to Head doesn't show who is ahead";
        // The start as a ring is GT-Like's alone
        auto* ring = root->findChild<QQuickItem*>("startRing");
        if (ring == nullptr || (ring->property("turn").toMap().isEmpty() && ring->isVisible()))
            return "the start's ring is missing, or shows without a start";
    }
    const QVariantMap mine = hud->tableModel().rows().value(3).toMap();
    const bool told =
        mine["player"].toBool() && mine["position"].toInt() == 4 && text("pitWallPlace") == "P4";
    scene.changeSettings(before);
    if (!told || !soon([&] { return visibleItem(root, "hudOrderRow") != nullptr; }))
        return "the race's tables don't know the player";
    return nullptr;
}

const char* SelfTest::tryRaceNotices() {
    QQuickItem* root = window_.overlay()->root();
    struct Case {
        QVariantMap call;
        double height;
    };
    const auto told = [](const char* kind, const char* tone, const char* icon, const char* flag, int pips) {
        return QVariantMap{{"kind", kind},
                           {"tone", tone},
                           {"icon", icon},
                           {"flag", flag},
                           {"urgent", QString(tone) == "bad"},
                           {"badge", "Badge"},
                           {"text", "What happened"},
                           {"detail", "Why"},
                           {"points", pips == 0 ? "2.75/5.0" : ""},
                           {"pips", pips},
                           {"filled", 1},
                           {"left", "3.2 s"},
                           {"progress", 0.4}};
    };
    for (const auto& [name, own] :
         {std::pair("limitsNotice", "hud.model.limits"), std::pair("raceCall", "hud.race.call")}) {
        auto* item = root->findChild<QQuickItem*>(name);
        if (item == nullptr || item->isVisible())
            return "a notice of race control is missing, or shows without a call";
        // As it would be told, and then its own again
        for (const Case& it : {Case{told("call", "warn", "", "blackWhite", 4), 36.0},
                               Case{told("call", "bad", "", "black", 0), 36.0},
                               Case{told("offTrack", "warn", "trackLimits", "", 4), 32.0},
                               Case{told("giveBack", "warn", "overtake", "", 0), 30.0}}) {
            item->setProperty("call", it.call);
            if (!soon([&] {
                    window_.overlay()->polish();
                    return item->isVisible() && item->height() >= it.height && item->height() <= 48.0 &&
                           item->width() > 150.0;
                }))
                return "a notice of race control doesn't show its call";
        }
        QQmlExpression back(qmlContext(item), item,
                            QStringLiteral("call = Qt.binding(() => %1)").arg(QLatin1String(own)));
        back.evaluate();
        if (back.hasError() || !soon([&] { return !item->isVisible(); }))
            return "a notice of race control stays";
    }
    return tryFlagNotices();
}

const char* SelfTest::tryFlagNotices() {
    QQuickItem* root = window_.overlay()->root();
    struct Case {
        const char* name;
        const char* own;
        QVariantMap call;
        double height;
    };
    const QVariantMap plate{{"flag", "doubleYellow"}, {"tone", "warn"}, {"badge", "VSC"},
                            {"spare", "+0.42s"},      {"text", "Slow down"}, {"ring", "bad"},
                            {"tooFast", false},       {"urgent", true}};
    const auto chip = [](const char* flag, const char* tone, bool big) {
        return QVariantMap{{"flag", flag}, {"tone", tone},    {"badge", "Badge"}, {"text", "What to do"},
                           {"ring", tone}, {"urgent", false}, {"big", big}};
    };
    QVariantMap red = plate;
    red["flag"] = "red";
    QVariantMap serve = plate;
    serve["flag"] = "";
    serve["icon"] = "pitLane";
    serve["spare"] = "";
    for (const Case& it : {Case{"safetyCarPlate", "hud.race.safetyCar", plate, 36.0},
                           Case{"directorFlag", "hud.race.director", red, 36.0},
                           Case{"toServe", "hud.race.toServe", serve, 36.0},
                           Case{"flagNotice", "hud.race.flag", chip("yellow", "warn", false), 32.0},
                           Case{"flagNotice", "hud.race.flag", chip("blue", "info", true), 48.0}}) {
        auto* item = root->findChild<QQuickItem*>(it.name);
        if (item == nullptr || item->isVisible())
            return "a flag's notice is missing, or shows without a flag";
        item->setProperty("call", it.call);
        if (!soon([&] {
                window_.overlay()->polish();
                return item->isVisible() && item->height() == it.height && item->width() > 150.0;
            }))
            return "a flag's notice doesn't show it";
        QQmlExpression back(qmlContext(item), item,
                            QStringLiteral("call = Qt.binding(() => %1)").arg(QLatin1String(it.own)));
        back.evaluate();
        if (back.hasError() || !soon([&] { return !item->isVisible(); }))
            return "a flag's notice stays";
    }
    return nullptr;
}

const char* SelfTest::tryRaceMenu() {
    SceneControls& scene = window_.scene();
    QQuickItem* root = window_.overlay()->root();
    const PlayerSettings before = scene.settings();
    const auto asks = [&](bool in) {
        const auto* card = root->findChild<QObject*>("restartCard");
        return card != nullptr && soon([&] {
                   const QQuickItem* focus = root->window()->activeFocusItem();
                   return card->property("opened").toBool() == in &&
                          card->property("visible").toBool() == in &&
                          (focus != nullptr && focus->property("text").toString() == "Keep driving") == in;
               });
    };
    pressKey(Qt::Key_Escape);
    if (!scene.paused() || visibleItem(root, "pauseRace1") == nullptr ||
        !visibleItem(root, "pauseRace1")->property("text").toString().endsWith(" of 4"))
        return "the pause menu doesn't say where the race is";
    if (scene.menuItems().filter("Watch replay", Qt::CaseSensitive).size() != 1 ||
        scene.menuItems().size() != 9 || scene.menuItems()[1] != "Restart race" ||
        scene.menuItems()[2] != "Race settings")
        return "the pause menu isn't a race's";
    // Its settings, changed: they ask for a start of their own
    pressKey(Qt::Key_Down);
    pressKey(Qt::Key_Down);
    pressKey(Qt::Key_Return);
    if (!soon([&] { return visibleItem(root, "raceSettingsApply") != nullptr && scene.settingsOpen(); }))
        return "the pause menu's Race settings didn't open";
    scene.setSettings({{"race.laps", 7.0}});
    if (!scene.raceChanges() || scene.menuItems()[1] != "Apply & restart race" ||
        !scene.liveState()->race->laps || *scene.liveState()->race->laps != 1)
        return "a race under way took other settings, or doesn't say that they wait";
    scene.changeSettings(before);
    if (scene.raceChanges())
        return "a race's own settings count as changed";
    QMetaObject::invokeMethod(root->findChild<QQuickItem*>("raceSettingsScreen"), "close");
    if (!soon([&] { return !scene.settingsOpen(); }) || !scene.paused() || scene.menuChoice() != 2)
        return "Race settings didn't go back to the pause menu";
    // Restarting asks first
    pressKey(Qt::Key_Up);
    pressKey(Qt::Key_Return);
    if (!asks(true) || !scene.paused())
        return "Restart race didn't ask";
    pressKey(Qt::Key_Return);
    if (!asks(false) || !scene.paused() || scene.liveState()->race->phase != RaceState::Phase::Racing)
        return "Keep driving didn't keep the race";
    pressKey(Qt::Key_Return);
    if (!asks(true))
        return "Restart race didn't ask a second time";
    pressKey(Qt::Key_Right);
    pressKey(Qt::Key_Return);
    if (!asks(false) || scene.paused())
        return "the race didn't start again from its question";
    return nullptr;
}

const char* SelfTest::tryPodium() {
    SceneControls& scene = window_.scene();
    QQuickItem* root = window_.overlay()->root();
    const auto* show = static_cast<RaceShow*>(scene.raceShow());
    const auto stage = [&](const char* name) { return soon([&] { return show->podiumStage() == name; }); };
    // The race that drives on, as if it were over: the player second of four
    auto over = std::make_shared<RaceState>(*scene.liveState()->race);
    const std::size_t player = over->order.size() - 1;
    std::size_t behind = 0;
    for (const std::size_t car : {std::size_t{1}, player, std::size_t{0}, std::size_t{2}}) {
        RaceResult& of = over->results.emplace_back();
        of = {.car = car, .player = car == player, .time = 80.0 + static_cast<double>(behind), .laps = 1};
        if (behind > 0)
            of.gap = static_cast<double>(behind);
        of.best = 80000.0 + 1000.0 * static_cast<double>(behind);
        behind++;
    }
    over->phase = RaceState::Phase::Finished;
    over->closed = true;
    // Its result is kept, too
    struct Kept {
        SceneControls& scene;
        QTemporaryDir folder{};
        explicit Kept(SceneControls& of) : scene(of) {
            scene.useRecord(DriverRecord(folder.path().toStdString()));
        }
        ~Kept() { scene.useRecord(std::nullopt); }
        Kept(const Kept&) = delete;
        Kept& operator=(const Kept&) = delete;
        std::vector<RaceRecord> races() const { return DriverRecord(folder.path().toStdString()).races(); }
    } const kept(scene);
    // Only the first has seen the flag: it waits, and nothing is shown yet
    auto early = std::make_shared<RaceState>(*over);
    early->closed = false;
    for (std::size_t i = 1; i < early->results.size(); i++)
        early->results[i].time = early->results[i].gap = std::nullopt;
    scene.pretendRace(early);
    if (!stage("waits") || show->takesScreen() || show->films() || visibleItem(root, "hudRaceLap") == nullptr)
        return "the podium doesn't wait for the first three";
    if (const auto races = kept.races(); races.size() != 1 || races[0].finish || races[0].closed)
        return "a race that others still drive isn't kept";
    scene.pretendRace(over);
    if (!stage("cars") || !show->films() || show->cars() == nullptr ||
        show->cars()->slotOf(player) == nullptr || show->cars()->slotOf(2) != nullptr)
        return "the first three's cars aren't on the podium";
    if (const auto races = kept.races();
        races.size() != 1 || races[0].finish != 2.0 || races[0].field != 4.0 || !races[0].closed)
        return "a race's result isn't kept as it firms up";
    const auto shownText = [&](const char* name) {
        const QQuickItem* item = visibleItem(root, name);
        return item != nullptr ? item->property("text").toString() : QString();
    };
    if (visibleItem(root, "podiumPlace") == nullptr || visibleItem(root, "hudRaceLap") != nullptr ||
        show->places().size() != 3 || !show->places().at(1).toMap().value("player").toBool())
        return "the first three aren't named, or the HUD stays";
    // Some frames of them drawn, too
    if (!soon([&, frames = 0]() mutable { return ++frames > 20; }))
        return "the podium's cars weren't drawn";
    // A key goes on, and does nothing else: Esc doesn't pause
    pressKey(Qt::Key_Escape);
    if (scene.paused() || !stage("board"))
        return "a key didn't go on from the podium's cars";
    if (!soon([&] { return visibleItem(root, "podiumCard") != nullptr; }) ||
        visibleItem(root, "podiumRow") == nullptr || visibleItem(root, "podiumFastest") == nullptr ||
        shownText("podiumGap").isEmpty() || !show->films() || show->cars() != nullptr)
        return "the podium isn't shown";
    const QVariantMap board = show->board();
    if (board.value("podium").toList().size() != 3 || board.value("rest").toList().size() != 1 ||
        board.value("fastest").toMap().value("lap").toString() != "1:20.000")
        return "the podium doesn't say who is where";
    if (!soon([&] { return show->boardShare() > 0.01; }))
        return "the podium's time doesn't run";
    QQuickItem* go = visibleItem(root, "podiumContinue");
    if (go == nullptr)
        return "the podium has no button to go on";
    QMetaObject::invokeMethod(go, "press");
    scene.state();
    if (!show->podiumStage().isEmpty() || show->takesScreen())
        return "the podium's button didn't go on";
    // Without the full-screen podium, only the cars
    scene.pretendRace(nullptr);
    scene.state();
    scene.setSettings({{"hud.fullPodium", false}});
    scene.pretendRace(over);
    if (!stage("cars"))
        return "the first three's cars went with the full-screen podium";
    const auto* result = root->findChild<QQuickItem*>("raceResults");
    if (kept.races().size() != 2 || result == nullptr || result->property("history").toList().size() != 2 ||
        scene.driverTotals().at(2).toMap().value("value").toString() != "2")
        return "the next race isn't kept, or the result page doesn't have it";
    pressKey(Qt::Key_Space);
    if (!show->podiumStage().isEmpty())
        return "the full-screen podium can't be turned off";
    scene.setSettings({{"hud.fullPodium", true}});
    scene.pretendRace(nullptr);
    if (!soon([&] { return !show->films() && visibleItem(root, "hudRaceLap") != nullptr; }))
        return "the driver's view didn't come back after the podium";
    return nullptr;
}

const char* SelfTest::tryRaceResult() {
    SceneControls& scene = window_.scene();
    QQuickItem* root = window_.overlay()->root();
    // With damage, a hit that nothing survives ends it for the player
    scene.setSettings({{"race.rulePreset", "open_wheel"}});
    if (!scene.raceChanges())
        return "a race's rules aren't among its settings";
    scene.setSettings({{"race.damage", "full"}});
    scene.restartRace();
    if (!soon([&] { return scene.racing() && scene.liveState() && scene.liveState()->race; }))
        return "the race didn't start again with other settings";
    if (!driveUntil(30.0, [](const DriveState& car) {
            return car.race && car.race->phase == RaceState::Phase::Racing;
        }))
        return "the race with other settings didn't start";
    scene.hitCar("rear", 60.0);
    if (!driveUntil(5.0, [](const DriveState& car) { return car.race->phase == RaceState::Phase::Finished; }))
        return "a wreck didn't end the race for the player";
    if (static_cast<HudModel*>(scene.hud())->limitsFoot().value("count").toString() != "0/4")
        return "the race didn't take the rules asked for";
    if (!soon([&] {
            return static_cast<RaceModel*>(scene.race())->call().value("text") == "You are out of the race";
        }))
        return "race control didn't say that the player is out";
    if (!soon([&] { return scene.resultsOpen() && visibleItem(root, "raceResultsCard") != nullptr; }))
        return "the race's result isn't shown";
    const auto* race = static_cast<RaceModel*>(scene.race());
    if (race->results().value("rows").toList().size() != 4 ||
        visibleItem(root, "raceResultsOut") == nullptr ||
        visibleItem(root, "raceResultsPlace")->property("text").toString() != "DNF")
        return "the race's result doesn't say how it ended";
    // Out of it, there is no podium to wait for: the page at once, over the car from outside and more quietly
    const auto* show = static_cast<RaceShow*>(scene.raceShow());
    if (!show->podiumStage().isEmpty() || show->cars() != nullptr)
        return "somebody who is out of the race sees the podium";
    if (!soon([&] { return show->films() && show->volume() < 0.95; }))
        return "the race's result isn't over the car from outside";
    if (visibleItem(root, "hudRaceLap") != nullptr)
        return "the HUD stayed under the race's result";
    const QQuickItem* again = visibleItem(root, "resultsRestart");
    if (again == nullptr || !soon([&] { return again->hasActiveFocus(); }))
        return "the race's result doesn't start on Restart race";
    // Esc still pauses, and the result comes back after it
    pressKey(Qt::Key_Escape);
    if (!scene.paused() || !soon([&] { return !scene.resultsOpen(); }))
        return "Esc didn't pause from the race's result";
    pressKey(Qt::Key_Escape);
    if (scene.paused() || !soon([&] { return scene.resultsOpen() && again->hasActiveFocus(); }))
        return "the race's result didn't come back";
    // The race again, from its start, and back to the result
    if (!soon([&] { return visibleItem(root, "raceResults")->property("ready").toBool(); }))
        return "the race's result took no press at all";
    pressKey(Qt::Key_Left);
    const QQuickItem* watch = visibleItem(root, "resultsReplay");
    if (watch == nullptr || !watch->hasActiveFocus())
        return "Left didn't go to the result's Watch replay";
    pressKey(Qt::Key_Return);
    if (!scene.replaying() || !scene.replay()->playing() || !soon([&] { return !scene.resultsOpen(); }) ||
        visibleItem(root, "replayControls") == nullptr ||
        scene.replay()->time() > scene.replay()->start() + 5.0)
        return "the race's result didn't show the race again";
    pressKey(Qt::Key_T);
    if (scene.replaying() || !soon([&] { return scene.resultsOpen() && watch->hasActiveFocus(); }))
        return "the race's result didn't come back after the replay";
    // A press meant for the car does nothing yet
    pressKey(Qt::Key_Left);
    if (!visibleItem(root, "resultsMenu")->hasActiveFocus())
        return "Left didn't go to the result's Main menu";
    pressKey(Qt::Key_Return);
    if (scene.title())
        return "the race's result took a press as it opened";
    if (!soon([&] { return visibleItem(root, "raceResults")->property("ready").toBool(); }))
        return "the race's result took no press at all";
    pressKey(Qt::Key_Return);
    if (!scene.title())
        return "the race's result didn't go to the main menu";
    return nullptr;
}

bool SelfTest::showsOfRace(const char* name) {
    const auto* board = window_.overlay()->root()->findChild<QQuickItem*>("raceBoard");
    const auto* item = board != nullptr ? board->findChild<QQuickItem*>(QLatin1String(name)) : nullptr;
    return item != nullptr && item->isVisible();
}

const char* SelfTest::tryRollingStart() {
    SceneControls& scene = window_.scene();
    using Stage = Formation::Stage;
    const auto stage = [](const DriveState& car, Stage from) {
        return car.race && car.race->formation && car.race->formation->stage >= from;
    };
    if (!driveUntil(20.0, [&](const DriveState& car) { return stage(car, Stage::Rolling); }))
        return "the race didn't roll to its start";
    scene.state();
    if (!showsOfRace("rollingBoard") || showsOfRace("rollingCount") || showsOfRace("launchCue") ||
        showsOfRace("startLights"))
        return "the rolling start's board isn't shown";
    if (!driveUntil(20.0, [&](const DriveState& car) { return stage(car, Stage::Three); }))
        return "the rolling start didn't count";
    scene.state();
    if (!showsOfRace("rollingCount"))
        return "the rolling start's count isn't shown";
    if (!driveUntil(20.0, [](const DriveState& car) { return car.race && !car.race->formation; }))
        return "the rolling start had no green flag";
    scene.state();
    if (showsOfRace("rollingBoard"))
        return "the rolling start's board stayed";
    scene.toTitle();
    return nullptr;
}

const char* SelfTest::tryQualifying() {
    SceneControls& scene = window_.scene();
    QQuickItem* root = window_.overlay()->root();
    if (!driveUntil(20.0, [](const DriveState& car) { return car.qualifying && car.qualifying->left < 299.0; }) ||
        scene.racing() || scene.liveState()->race || scene.othersMoving() > 0)
        return "the player doesn't qualify alone";
    scene.state();
    const QQuickItem* line = visibleItem(root, "qualifyingLine");
    if (line == nullptr || !line->property("text").toString().startsWith("4:"))
        return "qualifying's clock isn't shown";
    pressKey(Qt::Key_Escape);
    if (!scene.paused() || scene.menuItems()[2] != "End qualifying")
        return "the pause menu can't end qualifying";
    pressKey(Qt::Key_Down);
    pressKey(Qt::Key_Down);
    pressKey(Qt::Key_Return);
    if (scene.paused())
        return "the pause menu stayed after qualifying";
    const auto stands = [](const DriveState& car) { return car.race && car.race->gridFor.has_value(); };
    if (!driveUntil(30.0, stands))
        return "no grid came of qualifying";
    scene.state();
    const auto laps = [&] {
        std::vector<std::optional<double>> out;
        for (const RaceState::Qualifier& of : scene.liveState()->race->qualifiers)
            out.push_back(of.lap);
        return out;
    };
    const std::vector<std::optional<double>> made = laps();
    if (!scene.racing() || scene.qualifying() || made.size() != 4 || !made.front() || made.back() ||
        !scene.liveState()->race->order.back().player)
        return "the grid isn't as qualifying had it";
    if (!showsOfRace("raceStartsIn") || visibleItem(root, "qualifyingGrid") == nullptr ||
        visibleItem(root, "qualifyingClock") != nullptr)
        return "the grid that qualifying made isn't shown";
    const auto* show = static_cast<RaceShow*>(scene.raceShow());
    if (!show->films() || show->takesScreen())
        return "no camera goes round the car on qualifying's grid";
    scene.setSettings({{"hud.gtLike.startCamera", false}});
    scene.state();
    if (show->films())
        return "the start's camera can't be turned off";
    scene.setSettings({{"hud.gtLike.startCamera", true}});
    if (scene.menuItems()[1] != "Restart race" || scene.raceChanges())
        return "the pause menu isn't a race's after qualifying";
    // The same grid again: at once, and with other settings
    scene.restart();
    if (!driveUntil(20.0, stands) || laps() != made)
        return "the race started again on another grid than qualifying's";
    scene.setSettings({{"race.laps", 3.0}});
    scene.restartRace();
    if (scene.qualifying() || !driveUntil(20.0, stands) || laps() != made)
        return "a race with other settings lost its grid from qualifying";
    if (!driveUntil(20.0, [](const DriveState& car) { return car.race && car.race->lights == 1; }))
        return "the lights didn't come on after the grid was read";
    scene.state();
    if (visibleItem(root, "qualifyingGrid") != nullptr || showsOfRace("raceStartsIn"))
        return "qualifying's grid stayed under the lights";
    if (show->films())
        return "the start's camera stayed under the lights";
    scene.toTitle();
    return nullptr;
}

bool SelfTest::noWindowManager() const {
    return QGuiApplication::platformName() == "xcb" && qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY") &&
           qEnvironmentVariableIsEmpty("XDG_CURRENT_DESKTOP");
}

const char* SelfTest::tryInput() {
    // A second apart: two clicks in a row are no double click
    quint64 clock = 0;
    const auto mouse = [&](QEvent::Type type, QPointF at) {
        const bool down = type != QEvent::MouseButtonRelease;
        QMouseEvent event(type, at, window_.mapToGlobal(at),
                          type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                          down ? Qt::LeftButton : Qt::NoButton, Qt::NoModifier);
        event.setTimestamp(clock += 1000);
        QCoreApplication::sendEvent(&window_, &event);
    };
    const auto key = [&](Qt::Key which) {
        for (const auto type : {QEvent::KeyPress, QEvent::KeyRelease}) {
            QKeyEvent event(type, which, Qt::NoModifier);
            QCoreApplication::sendEvent(&window_, &event);
        }
    };
    SceneControls& scene = window_.scene();
    const auto press = [&](int which) {
        for (const auto type : {QEvent::KeyPress, QEvent::KeyRelease}) {
            QKeyEvent event(type, which, Qt::NoModifier);
            QCoreApplication::sendEvent(&window_, &event);
        }
        scene.state();
    };

    // The pause menu's question before Main menu: whether it comes in, with the focus on the choice that loses
    // nothing, or goes. Either takes it a few frames.
    const auto asks = [&](bool in) {
        const auto* card = window_.overlay()->root()->findChild<QObject*>("quitCard");
        for (int i = 0; card != nullptr && i < 200; i++) {
            QCoreApplication::processEvents();
            const QQuickItem* focus = window_.overlay()->root()->window()->activeFocusItem();
            const bool safe = focus != nullptr && focus->property("text").toString() == "Keep driving";
            if (card->property("opened").toBool() == in && card->property("visible").toBool() == in && safe == in)
                return scene.property("settingsOpen").toBool() == in;
            QThread::msleep(10);
        }
        return false;
    };
    // The pause menu's Main menu, and yes to its question
    const auto quitToTitle = [&] {
        scene.choose(static_cast<int>(SceneControls::MenuItem::MainMenu));
        if (!asks(true))
            return false;
        press(Qt::Key_Right);
        press(Qt::Key_Return);
        return asks(false) && scene.title();
    };

    // The title screen, Drive by its key, the pause menu, back to the title, and Drive by a click. With the
    // keyboard, as a window in front has it.
    QFocusEvent focusIn(QEvent::FocusIn);
    QCoreApplication::sendEvent(&window_, &focusIn);
    const auto* driveAction = window_.overlay()->root()->findChild<QQuickItem*>("driveAction");
    if (!scene.title() || driveAction == nullptr || !driveAction->isVisible())
        return "the program didn't start at the title screen";
    if (!driveAction->hasActiveFocus())
        return "Drive doesn't have the focus on the title screen";
    const Vec3 titleView = scene.state().camera.position;
    QThread::msleep(20);
    if (scene.state().camera.position == titleView)
        return "the car doesn't turn behind the title screen";
    const auto menuPlace = [&scene](const char* item) {
        return static_cast<int>(scene.menuItems().indexOf(item));
    };
    if (scene.canDrive()) {
        press(Qt::Key_Return);
        if (scene.title() || !scene.live() || scene.autopilot())
            return "Enter on Drive didn't start the player's car";
        if (driveAction->isVisible())
            return "the title screen stayed over the car";
        press(Qt::Key_Escape);
        press(Qt::Key_Down);
        press(Qt::Key_Down);
        press(Qt::Key_Return);
        QCoreApplication::processEvents();
        // The Garage: on its pages, Right to the next page, its TC a level up, Esc back to the pages, then closed onto
        // the pause menu
        {
            const QQuickItem* root = window_.overlay()->root();
            const auto item = [root](const char* name) { return root->findChild<QQuickItem*>(name); };
            auto* garageScreen = item("garageScreen");
            if (garageScreen == nullptr || !garageScreen->isVisible() || !scene.property("settingsOpen").toBool())
                return "the pause menu's Garage didn't open the Garage screen";
            window_.overlay()->polish();
            if (!item("garagePages")->hasActiveFocus())
                return "the Garage didn't start on its pages";
            press(Qt::Key_Right);
            window_.overlay()->polish();
            // Made by a Repeater: in the item tree, not among the QObject children
            QQuickItem* tc = shownItem(item("garagePage"), "row-tcLevel");
            if (tc == nullptr || !tc->isVisible())
                return "Right on the Garage's pages didn't show the electronics";
            const QObject* garage = scene.garage();
            const auto tcLevel = [garage] {
                return garage->property("values").toMap().value("tcLevel").toMap().value("value").toDouble();
            };
            const double was = tcLevel();
            QQuickItem* slider = shownItem(tc, "control-tcLevel");
            if (slider == nullptr)
                return "the Garage's TC has no slider";
            slider->forceActiveFocus();
            press(was < 12.0 ? Qt::Key_Right : Qt::Key_Left);
            if (std::abs(tcLevel() - was) != 1.0)
                return "Right on the Garage's TC didn't change it";
            // The car's second livery: Right from the first previews it, Enter puts it on
            const QQuickItem* liveries = item("garageLiveries");
            QQuickItem* first = shownItem(item("garageLiveries"), "livery0");
            if (liveries == nullptr || !liveries->isVisible() || first == nullptr)
                return "the Garage shows no liveries";
            first->forceActiveFocus();
            press(Qt::Key_Right);
            if (liveries->property("preview").toString() != kDefaultCarSkin || !scene.settings().carSkins.empty())
                return "Right on the Garage's liveries didn't preview the next";
            press(Qt::Key_Return);
            const CarSkins& kept = scene.settings().carSkins;
            if (!kept.contains(kDefaultCarId) || kept.at(kDefaultCarId) != kDefaultCarSkin ||
                scene.content().value("car").toMap().value("skin") != kDefaultCarSkin)
                return "Enter on the Garage's second livery didn't choose it";
            press(Qt::Key_Escape);
            if (!garageScreen->isVisible() || !item("garagePages")->hasActiveFocus())
                return "Esc in the Garage didn't step back to its pages";
            press(Qt::Key_Escape);
            if (garageScreen->isVisible() || !scene.paused() || scene.menuChoice() != menuPlace("Garage"))
                return "Esc didn't close the Garage onto the pause menu";
        }
        press(Qt::Key_Down);
        press(Qt::Key_Return);
        QCoreApplication::processEvents();
        // Conditions: on the weather that the drive began in; heavy rain, then noon, chosen with the keys
        {
            const QQuickItem* root = window_.overlay()->root();
            auto* conditions = root->findChild<QQuickItem*>("conditionsScreen");
            if (conditions == nullptr || !conditions->isVisible())
                return "the pause menu's Conditions didn't open";
            window_.overlay()->polish();
            const auto tile = [conditions](const char* name) { return shownItem(conditions, name); };
            const auto on = [&tile](const char* name) {
                const QQuickItem* item = tile(name);
                return item != nullptr && item->hasActiveFocus();
            };
            if (!on("weather-clear"))
                return "Conditions didn't start on the weather chosen";
            if (scene.hour() != 14.0)
                return "the drive didn't begin at midday";
            // Rain puts water on the road, and the car hears of it. It is below the first of three in a row,
            // or beside the one below that
            press(Qt::Key_Down);
            if (!on("weather-heavy_rain"))
                press(Qt::Key_Right);
            if (!on("weather-heavy_rain"))
                return "the pause menu's Conditions didn't reach heavy rain";
            press(Qt::Key_Return);
            for (int i = 0; i < 100 && !scene.raining(); i++) {
                QThread::msleep(10);
                scene.state();
            }
            if (!scene.raining() || scene.roadSurface() != "flooded" ||
                scene.settings().weather != "heavy_rain")
                return "heavy rain chosen in Conditions didn't come";
            const auto word = [root](const char* name) {
                const auto* item = root->findChild<QQuickItem*>(name);
                return item != nullptr ? item->property("text").toString() : QString();
            };
            if (word("hudSurface") != "flooded" || word("hudClock") != "14:00")
                return "the HUD doesn't show the weather";
            // What it is to bring, opened; and a green road, which the drive then has
            if (QQuickItem* moments = shownItem(conditions, "forecast"))
                moments->setProperty("open", true);
            window_.overlay()->polish();
            const QQuickItem* sky = shownItem(conditions, "forecastSky4");
            if (scene.forecast().size() != 5 || scene.ownForecast() || sky == nullptr ||
                sky->property("text").toString() != scene.forecast().last().toMap().value("sky").toString())
                return "Conditions doesn't show what heavy rain is to bring";
            scene.setSettings({{"conditions.surfacePreset", "green"}, {"realism", "casual"}});
            for (int i = 0; i < 100 && scene.state().rubber > 0.3; i++)
                QThread::msleep(10);
            if (scene.state().rubber > 0.3)
                return "a green road chosen in Conditions didn't come";
            if (QQuickItem* moments = shownItem(conditions, "forecast"))
                moments->setProperty("open", false);
            window_.overlay()->polish();
            scene.setSettings({{"conditions.surfacePreset", "natural"}, {"realism", "full"}});
            scene.chooseWeather("clear");
            // Down to the times, four or two in a row
            for (int i = 0; i < 4 && !on("time-dawn") && !on("time-morning"); i++)
                press(Qt::Key_Down);
            press(Qt::Key_Right);
            if (!on("time-noon"))
                press(Qt::Key_Right);
            if (!on("time-noon")) {
                press(Qt::Key_Down);
                press(Qt::Key_Left);
            }
            if (!on("time-noon"))
                return "the arrow keys didn't reach noon";
            press(Qt::Key_Return);
            for (int i = 0; i < 100 && scene.hour() != 12.0; i++) {
                QThread::msleep(10);
                scene.state();
            }
            if (scene.hour() != 12.0 || scene.settings().timeOfDay != "noon" ||
                scene.state().sky.elevation < 70.0)
                return "noon chosen in Conditions didn't come";
            scene.chooseTimeOfDay("midday");
            press(Qt::Key_Escape);
            if (conditions->isVisible() || !scene.paused() || scene.menuChoice() != menuPlace("Conditions"))
                return "Esc didn't close Conditions onto the pause menu";
        }
        press(Qt::Key_Down);
        press(Qt::Key_Return);
        QCoreApplication::processEvents();
        // The telemetry page, with no lap yet: it says so
        {
            auto* page = window_.overlay()->root()->findChild<QQuickItem*>("telemetryScreen");
            if (page == nullptr || !page->isVisible() || visibleItem(page, "telemetryEmpty") == nullptr)
                return "the pause menu's Lap telemetry didn't open, or shows a lap that nobody drove";
            press(Qt::Key_Escape);
            if (page->isVisible() || !scene.paused() || scene.menuChoice() != menuPlace("Lap telemetry"))
                return "Esc didn't close Lap telemetry onto the pause menu";
        }
        press(Qt::Key_Down);
        // There if the car has been there for a second
        if (scene.menuChoice() == menuPlace("Watch replay"))
            press(Qt::Key_Down);
        if (scene.menuChoice() == menuPlace("Multiplayer")) {
            press(Qt::Key_Return);
            QCoreApplication::processEvents();
            auto* page = window_.overlay()->root()->findChild<QQuickItem*>("multiplayerScreen");
            if (page == nullptr || !page->isVisible() || visibleItem(page, "roomHost") == nullptr)
                return "the pause menu's Multiplayer didn't open its page";
            press(Qt::Key_Escape);
            if (page->isVisible() || !scene.paused() || scene.menuChoice() != menuPlace("Multiplayer"))
                return "Esc didn't close Multiplayer onto the pause menu";
            press(Qt::Key_Down);
        } else if (scene.room().possible()) {
            return "the pause menu has no Multiplayer";
        }
        press(Qt::Key_Return);
        QCoreApplication::processEvents();
        const auto* settingsScreen = window_.overlay()->root()->findChild<QQuickItem*>("settingsScreen");
        if (settingsScreen == nullptr || !settingsScreen->isVisible())
            return "the pause menu's Settings didn't open the Settings screen";
        if (settingsScreen->property("categoryId") != "quick")
            return "the pause's Settings don't open on the quick ones";
        // From a card to its whole page, where a layout is picked by its picture
        const PlayerSettings pictured = scene.settings();
        auto* screen = const_cast<QQuickItem*>(settingsScreen);
        QQuickItem* link = nullptr;
        for (int i = 0; i < 4 && link == nullptr; i++) {
            screen->ensurePolished();
            QCoreApplication::sendPostedEvents();
            link = shownItem(screen, "quickLink-hud-layout");
        }
        if (link == nullptr || !QMetaObject::invokeMethod(link, "clicked"))
            return "the quick settings have no way to the HUD's page";
        QCoreApplication::sendPostedEvents();
        // Those after other projects' HUDs say whose they are
        const QQuickItem* credit = shownItem(screen, "hudCredit-tinypedal");
        if (credit == nullptr ||
            credit->property("text").toString() != QStringLiteral("by s-victor \u00b7 GPL-3.0") ||
            visibleItem(screen, "hudCredit-blade") != nullptr)
            return "the HUD's third-party layouts don't name their authors";
        QQuickItem* tile = shownItem(screen, "hudLayout-bare");
        if (tile == nullptr)
            return "the HUD's page has no pictures of the layouts";
        tile->forceActiveFocus();
        press(Qt::Key_Return);
        if (scene.settings().hudLayout != "bare" || !tile->property("chosen").toBool() ||
            shownItem(screen, "hudLayout-blade")->property("chosen").toBool())
            return "a layout's picture doesn't choose it";
        if (const char* problem = tryHudEditor(screen))
            return problem;
        scene.changeSettings(pictured);
        QMetaObject::invokeMethod(screen, "open", Q_ARG(QVariant, "quick"), Q_ARG(QVariant, QVariant()));
        QCoreApplication::sendPostedEvents();
        // Its keys are its own, even those it leaves (W isn't the pause menu's Up while it is open): Esc steps back
        // from the categories, closed onto the pause menu
        press(Qt::Key_W);
        press(Qt::Key_Escape);
        if (settingsScreen->isVisible() || !scene.paused() || scene.menuChoice() != menuPlace("Settings"))
            return "Esc didn't close the Settings screen onto the pause menu";
        press(Qt::Key_Down);
        if (!scene.paused() || scene.menuChoice() != menuPlace("Main menu"))
            return "the pause menu has no Main menu";
        press(Qt::Key_Return);
        // It asks first
        if (!asks(true) || scene.title() || !scene.live())
            return "Main menu didn't ask before it ended the drive";
        press(Qt::Key_Return);
        if (!asks(false) || scene.title() || !scene.paused() || scene.menuChoice() != menuPlace("Main menu"))
            return "Keep driving didn't go back to the pause menu";
        press(Qt::Key_Return);
        if (!asks(true))
            return "Main menu didn't ask a second time";
        press(Qt::Key_Escape);
        if (!asks(false) || scene.title() || !scene.paused())
            return "Esc on Main menu's question didn't go back to the pause menu";
        if (!quitToTitle() || scene.live() || !driveAction->isVisible())
            return "Main menu didn't go back to the title screen";
        if (!driveAction->hasActiveFocus())
            return "Drive didn't get the focus back";
        const QPointF onDrive = driveAction->mapToScene(QPointF(driveAction->width() / 2, driveAction->height() / 2));
        mouse(QEvent::MouseButtonPress, onDrive);
        mouse(QEvent::MouseButtonRelease, onDrive);
        if (scene.title() || !scene.live())
            return "clicking Drive didn't start the car";
        if (const char* problem = trySeat())
            return problem;
        if (const char* problem = tryFlight())
            return problem;
        if (const char* problem = tryMfd())
            return problem;
        if (!quitToTitle())
            return "the pause menu's Main menu did nothing";
    }

    // The panels: Down past Race AI to Circuit, Enter opens it with the cursor kept on its entry (in the
    // panel where the window is too narrow for the slim rail), E the next, Esc closes it onto its entry in
    // the full rail, Q with none open the last
    {
        const QQuickItem* root = window_.overlay()->root();
        const auto item = [root](const char* name) { return root->findChild<QQuickItem*>(name); };
        const QQuickItem* panelArea = item("panelArea");
        const bool wide = root->width() >= 1024;
        const auto onEntry = [&](const char* entry) { return wide ? item(entry)->hasActiveFocus() : panelArea->hasActiveFocus(); };
        if (panelArea == nullptr || item("railCircuit") == nullptr)
            return "the title screen has no panels";
        if (!driveAction->hasActiveFocus())
            return "Drive doesn't have the focus back on the title screen";
        press(Qt::Key_Down);
        if (item("railRace") == nullptr || !item("railRace")->hasActiveFocus())
            return "Down from Drive didn't reach Race AI";
        press(Qt::Key_Down);
        if (!item("railMultiplayer")->hasActiveFocus())
            return "Down from Race AI didn't reach Multiplayer";
        press(Qt::Key_Down);
        if (!item("railCircuit")->hasActiveFocus())
            return "Down from Multiplayer didn't reach Circuit";
        press(Qt::Key_Return);
        if (!panelArea->isVisible())
            return "Enter on Circuit didn't open its panel";
        if (!onEntry("slimCircuit"))
            return "Enter on Circuit didn't keep the cursor on its entry";
        press(Qt::Key_E);
        if (!onEntry("slimGarage") || item("panelFrame")->property("title").toString() != "Garage")
            return "E didn't step to the Garage";
        press(Qt::Key_Escape);
        if (panelArea->isVisible() || !item("railGarage")->hasActiveFocus())
            return "Esc didn't close the panel onto its entry";
        press(Qt::Key_Q);
        if (!panelArea->isVisible() || !onEntry("slimMods"))
            return "Q didn't open the last panel";
        if (const char* problem = tryMods())
            return problem;
        press(Qt::Key_Escape);
        if (panelArea->isVisible())
            return "Esc didn't close Mods";
        if (const char* problem = tryRoomPage())
            return problem;
        if (const char* problem = tryMusic())
            return problem;
        if (const char* problem = tryCareer())
            return problem;

        // The menus' sounds, each apart from the last: none while they are off, then what each press did
        UiCues& cues = UiCues::instance();
        if (cues.available()) {
            const auto sounds = [&](int which) {
                QCoreApplication::processEvents();
                QThread::msleep(200);
                const qsizetype before = cues.count();
                press(which);
                QCoreApplication::processEvents();
                const qsizetype more = cues.count() - before;
                return more == 0 ? QString() : more == 1 ? cues.last() : QStringLiteral("several");
            };
            const PlayerSettings silent = scene.settings();
            item("driveAction")->forceActiveFocus();
            if (!sounds(Qt::Key_Down).isEmpty())
                return "the menus made a sound with their sounds off";
            PlayerSettings loud = silent;
            loud.audio.uiSound = true;
            scene.changeSettings(loud);
            if (sounds(Qt::Key_Up) != "move")
                return "Up to Drive didn't sound like a move";
            if (sounds(Qt::Key_E) != "tab" || sounds(Qt::Key_Escape) != "back")
                return "E and Esc on the title screen didn't sound like a tab and a step back";
            item("railCircuit")->forceActiveFocus();
            if (sounds(Qt::Key_Return) != "confirm" || sounds(Qt::Key_Escape) != "back")
                return "Enter on Circuit and Esc didn't sound like a choice and a step back";
            if (scene.canDrive()) {
                item("driveAction")->forceActiveFocus();
                if (sounds(Qt::Key_Return) != "start")
                    return "Drive didn't sound like the start";
                if (!sounds(Qt::Key_Left).isEmpty() || !sounds(Qt::Key_Escape).isEmpty() || !scene.paused())
                    return "a key sounded while driving";
                if (sounds(Qt::Key_Down) != "move" || sounds(Qt::Key_Escape) != "back" || scene.paused())
                    return "the pause menu's keys didn't sound like a move and a step back";
                press(Qt::Key_Escape);
                if (!quitToTitle())
                    return "the pause menu's Main menu did nothing";
            }
            scene.changeSettings(silent);
        }
    }

    // The Settings screen from the rail: Right into the pane (the assist level), Right and Enter pick Sim, Y shows Advanced, and
    // Esc steps back (pane, categories, closed) onto the rail's Settings
    {
        const QQuickItem* root = window_.overlay()->root();
        const auto item = [root](const char* name) { return root->findChild<QQuickItem*>(name); };
        QQuickItem* screen = item("settingsScreen");
        QQuickItem* entry = item("railSettings");
        if (screen == nullptr || entry == nullptr)
            return "the title screen has no Settings screen";
        const PlayerSettings before = scene.settings();
        entry->forceActiveFocus();
        press(Qt::Key_Return);
        window_.overlay()->polish();
        if (!screen->isVisible() || !scene.property("settingsOpen").toBool())
            return "Settings on the rail didn't open the Settings screen";
        if (!item("settingsCategories")->hasActiveFocus())
            return "the Settings screen didn't start on its categories";
        press(Qt::Key_Right);
        press(Qt::Key_Right);
        press(Qt::Key_Return);
        if (scene.settings().assistPreset != "pro")
            return "Right and Enter on the assist level's tiles didn't choose Sim";
        if (scene.settings().racingLine)
            return "Sim left the racing line on";
        // Under it the racing line, and its options, which open and take the focus. The rows are laid out
        // first.
        for (int i = 0; i < 3; i++) {
            QCoreApplication::processEvents();
            window_.overlay()->polish();
        }
        // In this narrow window the tile beside Sim is taller, and comes first on the way down
        const auto onLine = [root] {
            const QQuickItem* at = root->window()->activeFocusItem();
            while (at != nullptr && at->objectName() != "row-racingLine")
                at = at->parentItem();
            return at != nullptr;
        };
        for (int i = 0; i < 2 && !onLine(); i++)
            press(Qt::Key_Down);
        press(Qt::Key_Return);
        if (!scene.settings().racingLine || scene.settings().assistPreset != "pro")
            return "Enter on the racing line's row didn't show it";
        press(Qt::Key_Down);
        press(Qt::Key_Return);
        QCoreApplication::processEvents();
        window_.overlay()->polish();
        press(Qt::Key_Right);
        if (scene.settings().line.shows != "zones")
            return "the racing line's options didn't open with the focus on the first";
        press(Qt::Key_Y);
        if (scene.settings().detail != "advanced")
            return "Y didn't switch the Settings screen to Advanced";
        press(Qt::Key_Escape);
        press(Qt::Key_Escape);
        if (!screen->isVisible() || !item("settingsCategories")->hasActiveFocus())
            return "Esc in the Settings screen didn't step back to its categories";
        press(Qt::Key_Escape);
        if (screen->isVisible() || scene.property("settingsOpen").toBool() || !entry->hasActiveFocus())
            return "Esc didn't close the Settings screen onto its rail entry";
        scene.changeSettings(before);

        // Choosing keys and buttons: the screen asks for one, and the next is it
        ControlBindings& bindings = scene.bindings();
        const auto open = [&](const char* tab) {
            QMetaObject::invokeMethod(screen, "open", Q_ARG(QVariant, "controls"), Q_ARG(QVariant, tab));
            for (int i = 0; i < 3; i++) {
                QCoreApplication::processEvents();
                window_.overlay()->polish();
            }
        };
        const auto slotOf = [&](const char* row) { return shownItem(shownItem(screen, row), "slot"); };
        open("keyboard");
        QQuickItem* slot = slotOf("key-headlights");
        if (slot == nullptr)
            return "the Settings screen has no key for the headlights";
        slot->forceActiveFocus();
        press(Qt::Key_Return);
        const std::vector<std::string>& lights = keysOf(scene.settings().keys, KeyAction::Headlights);
        if (bindings.waiting().value("action") != "headlights" || slot->property("text") != "Press a key")
            return "Enter on a key's place didn't wait for another";
        press(Qt::Key_F11);
        if (window_.fullscreenWanted() || bindings.notice().value("why") != "reserved" || !bindings.waits())
            return "F11 was given to an action";
        // Tab and the arrows would move the focus
        press(Qt::Key_Tab);
        if (bindings.waits() || lights != std::vector<std::string>{"Tab"} ||
            slot->property("text") != "Tab" || bindings.notice().value("action") != "handbrake" ||
            !slot->hasActiveFocus())
            return "the next key pressed wasn't given to the headlights";
        press(Qt::Key_Return);
        press(Qt::Key_Escape);
        if (bindings.waits() || !screen->isVisible() || lights != std::vector<std::string>{"Tab"})
            return "Esc didn't stop the wait for a key";
        // The cross beside it takes the key away, and the focus stays
        QMetaObject::invokeMethod(shownItem(slot->parentItem(), "clear"), "clicked");
        if (!lights.empty() || !slot->hasActiveFocus())
            return "a key couldn't be taken from its action";

        InputDevice pad;
        pad.id = 9001;
        pad.gamepad = true;
        pad.axes.assign(6, {0.0, true});
        pad.buttons.assign(15, false);
        InputDevice box = pad;
        box.id = 9002;
        box.gamepad = false;
        box.name = "Button box";
        box.vendor = 0x1234;
        box.product = 0x5678;
        const auto pressedOn = [&](const char* tab, const char* row, InputDevice& on, std::size_t button) {
            open(tab);
            QQuickItem* place = slotOf(row);
            if (place == nullptr)
                return false;
            place->forceActiveFocus();
            press(Qt::Key_Return);
            bindings.update({pad, box}, 0.0);
            on.buttons[button] = true;
            bindings.update({pad, box}, 10.0);
            // The menus wait until it is let go
            const bool held = bindings.holdsMenus() && !bindings.waits();
            on.buttons[button] = false;
            bindings.update({pad, box}, 20.0);
            return held && !bindings.holdsMenus();
        };
        // SDL's 10 is the right shoulder, 5 in a browser
        // The device that drives, beside a wheel
        InputDevice wheel = box;
        wheel.id = 9004;
        wheel.name = "G29";
        wheel.vendor = 0x046d;
        wheel.product = 0xc24f;
        const auto drives = [&] {
            bindings.update({pad, wheel}, 0.0);
            for (const QVariant& one : bindings.devices())
                if (one.toMap().value("drives").toBool())
                    return one.toMap().value("kind").toString();
            return QString();
        };
        open("device");
        // Before, not after: it may let a frame in, which reads the devices really plugged in
        QCoreApplication::sendPostedEvents();
        const QString first = drives();
        QQuickItem* choice = shownItem(shownItem(screen, "row-activeDevice"), "tile-controller");
        if (first != "wheel" || choice == nullptr || choice->property("badge") != "Connected" ||
            shownItem(screen, "device-wheel") == nullptr)
            return "the Device page doesn't show what is plugged in";
        choice->forceActiveFocus();
        press(Qt::Key_Return);
        if (scene.settings().activeDevice != "controller" || drives() != "controller")
            return "choosing the controller left the car to the wheel";
        scene.changeSettings(before);
        if (!pressedOn("controller", "pad-restart", pad, 10) ||
            buttonOf(scene.settings().padButtons, PadAction::Restart) != 5)
            return "a gamepad's button couldn't be chosen";
        if (!pressedOn("wheel", "wheel-hud", box, 3) ||
            scene.settings().wheel.buttons[static_cast<std::size_t>(PadAction::Hud)] !=
                WheelButton{"1234:5678", 3, -1, 0})
            return "a button box's button couldn't be chosen";
        if (const QQuickItem* row = shownItem(screen, "wheel-hud"); row->property("hint") != "Button box")
            return "the Settings screen doesn't say which device a button is on";

        // Calibrating a wheel that isn't known, all by the keys: the rim to the left, then the throttle and
        // the brake pressed and let go
        InputDevice rim = box;
        rim.id = 9003;
        rim.name = "Wheel";
        rim.product = 0x9abc;
        rim.axes = {{0.0, true}, {1.0, true}, {-1.0, true}};
        double now = 1000.0;
        const auto at = [&](std::size_t axis, double value, int frames) {
            rim.axes[axis].value = value;
            for (int i = 0; i < frames; i++)
                bindings.update({pad, rim}, now += 20.0);
            // The page's own late calls only: a real frame would come with the devices that are really there
            QCoreApplication::sendPostedEvents();
            window_.overlay()->polish();
        };
        const auto measures = [&](const char* part, const char* stage) {
            const QVariantMap c = bindings.calibration();
            return c.value("part") == QLatin1String(part) && c.value("stage") == QLatin1String(stage);
        };
        // The button with the focus, by its name
        const auto focused = [&] {
            const QQuickItem* on = screen->window()->activeFocusItem();
            return on != nullptr ? on->objectName() : QString();
        };
        at(0, 0.0, 1);
        open("wheel");
        QQuickItem* all = shownItem(shownItem(screen, "axes-all"), "calibrate");
        if (all == nullptr || bindings.wheelAxes().value("steer").toMap().contains("axis"))
            return "the Settings screen has no way to calibrate a wheel";
        all->forceActiveFocus();
        press(Qt::Key_Return);
        at(0, 0.0, 1);
        if (!measures("steer", "rest") || focused() != "continue" || bindings.holdsMenus())
            return "Calibrate all didn't start with the wheel's rim";
        press(Qt::Key_Return);
        at(0, 0.0, 1);
        if (!measures("steer", "act") || focused() != "cancel" || !bindings.holdsMenus())
            return "Continue didn't start to measure the rim";
        at(0, -0.3, 20);
        const auto& axes = scene.settings().wheel.axes;
        if (axes.steer != WheelRim{"1234:9abc", 0, 0.0, false} || !measures("throttle", "rest") ||
            focused() != "continue")
            return "the rim turned to the left wasn't found, or the throttle didn't follow";
        press(Qt::Key_Return);
        at(1, 1.0, 1);
        at(1, -0.8, 1);
        if (!measures("throttle", "locked") || focused() != "save" || bindings.calibrationMeter() != 1.0)
            return "the throttle pressed wasn't found";
        at(1, 1.0, 1);
        if (axes.throttle != WheelAxis{"1234:9abc", 1, 1.0, -0.8} || !measures("brake", "rest"))
            return "the throttle let go wasn't saved, or the brake didn't follow";
        press(Qt::Key_Return);
        at(2, -1.0, 1);
        at(2, 0.5, 1);
        // Held down, and saved by the button that has the focus
        press(Qt::Key_Return);
        at(2, 0.5, 1);
        if (axes.brake != WheelAxis{"1234:9abc", 2, -1.0, 0.5} || !bindings.calibration().isEmpty() ||
            focused() != "calibrate")
            return "Save didn't end the calibration with the brake";
        const QQuickItem* live = shownItem(shownItem(screen, "axis-brake"), "live");
        if (live == nullptr || live->property("value") != 1.0)
            return "the brake held down doesn't show under its row";
        at(2, -1.0, 1);
        // Esc ends one and leaves the screen open; Delete puts back what there was
        press(Qt::Key_Return);
        at(2, -1.0, 1);
        press(Qt::Key_Escape);
        if (!bindings.calibration().isEmpty() || !screen->isVisible() || focused() != "calibrate" ||
            !axes.brake)
            return "Esc didn't end a calibration";
        press(Qt::Key_Delete);
        if (axes.brake || !axes.throttle)
            return "Delete on the brake's row didn't take its calibration away";
        bindings.update({}, 30.0);
        QMetaObject::invokeMethod(screen, "close");
        scene.changeSettings(before);
    }

    // Drive with a panel open (by a click on the slim rail's Drive where it shows), then Esc: the title screen must let
    // go of the keys once it hides. As a player's run has it, without the test panel, which takes the focus itself
    if (scene.canDrive()) {
        QObject* page = window_.overlay()->root();
        page->setProperty("dev", false);
        press(Qt::Key_Q);
        window_.overlay()->polish();
        const auto* slimDrive = window_.overlay()->root()->findChild<QQuickItem*>("slimDrive");
        if (slimDrive != nullptr && slimDrive->isVisible()) {
            const QPointF at = slimDrive->mapToScene(QPointF(slimDrive->width() / 2, slimDrive->height() / 2));
            // No move first: a click where the pointer already rests leaves the cursor on the panel's entry
            mouse(QEvent::MouseButtonPress, at);
            mouse(QEvent::MouseButtonRelease, at);
            if (scene.title() || !scene.live())
                return "clicking the slim rail's Drive didn't start the car";
        } else {
            scene.drive();
        }
        const auto* titleScreen = window_.overlay()->root()->findChild<QQuickItem*>("titleScreen");
        if (titleScreen == nullptr || titleScreen->hasActiveFocus())
            return "the title screen kept the focus once hidden";
        press(Qt::Key_Escape);
        if (!scene.paused())
            return "Esc didn't pause the car driven from a panel";
        if (!quitToTitle())
            return "the pause menu's Main menu did nothing";
        page->setProperty("dev", true);
    }

    // The car behind the title stands on the road, on its own wheels
    for (const WheelPose& wheel : scene.parked().wheels) {
        if (!wheel.road || wheel.hubHeight - *wheel.road < 0.15 || wheel.hubHeight - *wheel.road > 0.5)
            return "the parked car doesn't stand on the road";
    }

    // The test panel (--dev) and the scene behind it, first without the keyboard, the car turning as at the start
    scene.setTitle(false);
    scene.setSpinning(true);
    QFocusEvent focusOut(QEvent::FocusOut);
    QCoreApplication::sendEvent(&window_, &focusOut);
    // Laid out only now that it shows
    window_.overlay()->polish();
    const auto* button = window_.overlay()->root()->findChild<QQuickItem*>("spinButton");
    if (button == nullptr)
        return "the interface has no button";
    const QPointF onButton = button->mapToScene(QPointF(button->width() / 2, button->height() / 2));

    mouse(QEvent::MouseButtonPress, onButton);
    mouse(QEvent::MouseButtonRelease, onButton);
    if (scene.spinning())
        return "clicking the button did nothing";
    const double still = scene.view().yaw;
    mouse(QEvent::MouseButtonPress, onButton);
    mouse(QEvent::MouseMove, QPointF(600, 350));
    mouse(QEvent::MouseButtonRelease, QPointF(600, 350));
    if (scene.spinning())
        return "letting go outside the button pressed it";
    if (scene.view().yaw != still)
        return "the scene got the button's mouse events";
    mouse(QEvent::MouseButtonPress, QPointF(600, 350));
    mouse(QEvent::MouseMove, QPointF(650, 350));
    mouse(QEvent::MouseButtonRelease, QPointF(650, 350));
    const double dragged = scene.view().yaw;
    if (dragged == still)
        return "dragging the scene did nothing";
    mouse(QEvent::MouseMove, QPointF(620, 350));
    if (scene.view().yaw != dragged)
        return "the scene still turned with the mouse's button let go";
    QWheelEvent wheel(QPointF(600, 350), window_.mapToGlobal(QPointF(600, 350)), QPoint(), QPoint(0, 120),
                      Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
    const double distance = scene.view().distance;
    QCoreApplication::sendEvent(&window_, &wheel);
    if (scene.view().distance >= distance)
        return "the mouse wheel didn't zoom";
    key(Qt::Key_Left);
    if (scene.view().yaw == dragged)
        return "the scene didn't get the arrow key";
    // Without the keyboard, as when another window is in front, Qt gives keys to nothing in the interface
    QCoreApplication::sendEvent(&window_, &focusIn);
    key(Qt::Key_Space);
    if (!scene.spinning())
        return "the space bar didn't press the button";

    scene.setSpinning(false);
    const Vec3 atCar = scene.state().camera.position;
    scene.setFlying(true);
    QThread::msleep(20);
    const Vec3 start = scene.state().camera.position;
    QThread::msleep(20);
    if (start == atCar || scene.state().camera.position == start)
        return "the camera doesn't fly";
    scene.setFlying(false);
    if (scene.state().camera.position != atCar)
        return "the camera didn't come back to the car";
    // Recordings are made with a tool: a computer may have none
    scene.setDriving(true);
    if (scene.driving()) {
        // Every view this car has, round the car last, and back to the first
        QStringList names;
        const QString first = scene.seatName();
        do {
            const Vec3 before = scene.state().camera.position;
            QThread::msleep(20);
            if (scene.state().camera.position == before)
                return "the recorded lap stands still";
            names << scene.seatName();
            scene.changeSeat();
        } while (scene.seatName() != first && names.size() < 20);
        if (names != QStringList{"chase", "chase_far", "around", "cockpit", "dash", "tv_pod", "hood", "nose",
                                 "chase_close"})
            return "the camera key does not go round the nine views in their order";
        for (const char* other : {"cockpit_shoulder", "chase_low", "helicopter", "chase"}) {
            const Vec3 before = scene.state().camera.position;
            scene.setSeatName(other);
            if (scene.seatName() != other || scene.state().camera.position == before)
                return "a view from the settings isn't shown";
        }
        if (const char* problem = tryMirrors())
            return problem;
    }
    // The garage's setup kept for the car goes on it as it starts: here a lighter fuel load
    QTemporaryDir garageFolder;
    constexpr double kLessFuel = 12.0;
    if (const CarData* car = scene.carData(); car && garageFolder.isValid()) {
        GarageFile garage(std::filesystem::path(garageFolder.path().toStdString()) / "garage.json");
        ChassisSetup lighter;
        lighter[ChassisField::FuelDeltaKg] = -kLessFuel;
        garage.keep(car->garageKey, lighter);
        scene.useGarage(garage);
    }
    scene.setAutopilot(true);
    if (scene.autopilot()) {
        if (const CarData* car = scene.carData()) {
            std::optional<DriveState> now;
            for (int i = 0; i < 50 && !(now && now->fuel < car->garage.usualFuel - 1.0); i++) {
                scene.state();
                QThread::msleep(10);
                now = scene.liveState();
            }
            const double wanted = js::max(car->garage.leastFuel, car->garage.usualFuel - kLessFuel);
            if (!now || std::abs(now->fuel - wanted) > 0.5)
                return "the garage's kept setup didn't reach the car";
            // Saved setups: a pressure raised, saved by name, all reset and undone, loaded back, deleted and undone,
            // each kept in the file
            QObject* model = scene.garage();
            const auto value = [model](const char* id) {
                return model->property("values").toMap().value(id).toMap().value("value").toDouble();
            };
            const auto presets = [model] { return model->property("presets").toList(); };
            const auto call = [model](const char* method, const QString& argument = {}) {
                if (argument.isNull())
                    QMetaObject::invokeMethod(model, method);
                else
                    QMetaObject::invokeMethod(model, method, Q_ARG(QString, argument));
            };
            const GarageFile file(std::filesystem::path(garageFolder.path().toStdString()) / "garage.json");
            const double base = value("psiFL");
            QMetaObject::invokeMethod(model, "setValue", Q_ARG(QString, "psiFL"), Q_ARG(double, base + 1.0));
            const double raised = value("psiFL");
            call("savePreset", "Self test");
            if (raised <= base || presets().size() != 1 ||
                presets().front().toMap().value("name").toString() != "Self test" ||
                file.presets(car->garageKey, car->garage).size() != 1)
                return "the Garage didn't save a setup by name";
            const QString id = presets().front().toMap().value("id").toString();
            call("resetAll");
            if (value("psiFL") == raised || !model->property("note").toMap().value("undo").toBool())
                return "the Garage's Reset all didn't reset with an Undo";
            call("undo");
            if (value("psiFL") != raised)
                return "the Garage's Undo didn't bring the setup back";
            call("resetAll");
            call("loadPreset", id);
            if (value("psiFL") != raised || !file.tyres(car->garageKey, sheetTyreRanges(car->garage.sheet)))
                return "the Garage didn't load a saved setup";
            call("deletePreset", id);
            if (!presets().empty() || !file.presets(car->garageKey, car->garage).empty())
                return "the Garage didn't delete a saved setup";
            call("undo");
            if (presets().size() != 1 || file.presets(car->garageKey, car->garage).size() != 1)
                return "the Garage's Undo didn't bring a deleted setup back";
            // Shared: the setup exported to a file, found and read back, applied and saved under its name (then
            // "Name (2)"), and its code on the clipboard
            {
                auto* garage = qobject_cast<GarageModel*>(model);
                QTemporaryDir exports;
                const std::filesystem::path folder(exports.path().toStdString());
                garage->setFolders({.exports = folder, .imports = {folder}});
                garage->exportFile("Shared", "Self test car");
                const QVariantList files = garage->importFiles();
                if (files.size() != 1 ||
                    files.front().toMap().value("name").toString() !=
                        QString::fromStdString("setup-" + car->model + "-Shared.json"))
                    return "the Garage's exported setup wasn't found in its folder";
                const QString code = garage->readFile(files.front().toMap().value("path").toString());
                const std::optional<SharedSetup> read = decodeSetupShareCode(code.toStdU16String());
                if (!read || read->name != u"Shared" || read->vehicle != car->model)
                    return "the Garage's exported setup didn't read back";
                call("resetAll");
                garage->applyCode(code, true);
                if (std::abs(value("psiFL") - raised) > 0.051 || presets().size() != 2 ||
                    presets().front().toMap().value("name").toString() != "Shared")
                    return "the Garage didn't apply and save a shared setup";
                garage->applyCode(code, true);
                if (presets().size() != 3 || presets().front().toMap().value("name").toString() != "Shared (2)")
                    return "the Garage saved a shared setup over one of the same name";
                garage->copyCode("", "Clipped");
                const QString clipped = QGuiApplication::clipboard()->text();
                const std::optional<SharedSetup> back = decodeSetupShareCode(clipped.toStdU16String());
                if (!back || back->name != u"Clipped" || garage->property("copied").toString() != "current")
                    return "the Garage's share code didn't reach the clipboard";
                while (!presets().empty())
                    call("deletePreset", presets().front().toMap().value("id").toString());
                garage->setFolders({});
            }
            call("resetAll");
            call("dismissNote");
        }
        if (scene.driving())
            return "the recorded lap goes on beside the autopilot";
        const Vec3 onGrid = scene.state().camera.position;
        for (int i = 0; i < 150; i++) {
            scene.state();
            QThread::msleep(10);
        }
        if (scene.state().camera.position == onGrid)
            return "the autopilot doesn't drive";
        // A key takes the car from the autopilot, and the player drives it
        const auto hold = [this](int which, QEvent::Type type) {
            QKeyEvent event(type, which, Qt::NoModifier);
            QCoreApplication::sendEvent(&window_, &event);
        };
        hold(Qt::Key_W, QEvent::KeyPress);
        scene.state();
        if (scene.autopilot() || !scene.live())
            return "a key didn't take the car from the autopilot";
        hold(Qt::Key_A, QEvent::KeyPress);
        for (int i = 0; i < 60; i++) {
            scene.state();
            QThread::msleep(10);
        }
        hold(Qt::Key_A, QEvent::KeyRelease);
        hold(Qt::Key_W, QEvent::KeyRelease);
        if (!scene.playerSteering() || *scene.playerSteering() >= 0.0)
            return "the player's keys don't steer the car";
        // A gamepad and a wheel, turned to opposite sides: the one chosen steers, and only it
        {
            const PlayerSettings kept = scene.settings();
            PadReading right;
            right.leftX = 1.0;
            WheelReading left;
            left.steer = -0.5;
            left.steerHeard = true;
            const auto steered = [&](const char* choice) {
                PlayerSettings next = kept;
                next.activeDevice = choice;
                scene.changeSettings(next);
                for (int i = 0; i < 80; i++) {
                    scene.setGamepad(right);
                    scene.setWheel(left);
                    scene.state();
                    QThread::msleep(10);
                }
                return scene.playerSteering().value_or(0.0);
            };
            const double byWheel = steered("auto");
            const double byPad = steered("controller");
            const double byKeys = steered("keyboard");
            scene.setGamepad(std::nullopt);
            scene.setWheel(std::nullopt);
            scene.changeSettings(kept);
            if (byWheel >= -0.05 || byPad <= 0.05 || std::abs(byKeys) > 0.02)
                return "the device chosen in Settings isn't the one that steers";
        }
        // The Garage's live tyres card: the four corners from the car while it's watched, nothing while it isn't
        {
            QObject* garage = scene.garage();
            const auto corners = [garage] {
                return garage->property("liveTyres").toMap().value("corners").toList();
            };
            garage->setProperty("watching", true);
            scene.state();
            const QVariantList four = corners();
            if (four.size() != 4 || four.front().toMap().value("temperature").toString().isEmpty() ||
                garage->property("liveTyres").toMap().value("window").toString().isEmpty())
                return "the Garage's live tyres card didn't get the car's tyres";
            garage->setProperty("watching", false);
            scene.state();
            if (!corners().isEmpty())
                return "the Garage's live tyres card is worked out while nobody watches it";
        }
        // The computer's use: F9 shows it, measured once a second, and hides it
        {
            const auto* plate = window_.overlay()->root()->findChild<QQuickItem*>("usagePlate");
            press(Qt::Key_F9);
            if (!plate || !plate->isVisible() || !scene.usageShown())
                return "F9 didn't show the computer's use";
            press(Qt::Key_F9);
            if (plate->isVisible() || scene.usageShown())
                return "F9 didn't hide the computer's use";
            // Left on, for the frames to come: finish() reads it
            press(Qt::Key_F9);
        }
        if (const char* problem = tryKeptLaps(true))
            return problem;
        if (const char* problem = tryGhost())
            return problem;
        // The racing line: R hides and shows it; the lines along the road's edges come by their setting
        {
            const PlayerSettings before = scene.settings();
            const auto pieces = [&scene] {
                const SceneState seen = scene.state();
                return std::pair(seen.racingLine.size(), seen.roadEdges.size());
            };
            if (pieces().first == 0 || pieces().second != 0)
                return "the racing line isn't shown while driving, or the road's edges are";
            press(Qt::Key_R);
            if (pieces().first != 0 || scene.settings().racingLine)
                return "R didn't hide the racing line";
            scene.setSettings({{"racingLineStyle.edges", true}});
            if (pieces().first != 0 || pieces().second == 0)
                return "the road's edges aren't drawn without the racing line";
            press(Qt::Key_R);
            if (pieces().first == 0)
                return "R didn't bring the racing line back";
            scene.changeSettings(before);
        }
        // The headlights: U switches them, Y flashes them while it is held; then another key switches them
        {
            const auto reach = [&scene] {
                const std::vector<LampSpot> beams = scene.state().headlamps;
                return beams.empty() ? 0.0 : beams.front().range;
            };
            if (reach() != 0.0)
                return "the headlights are on in daylight";
            hold(Qt::Key_Y, QEvent::KeyPress);
            const double flash = reach();
            hold(Qt::Key_Y, QEvent::KeyRelease);
            press(Qt::Key_U);
            QThread::msleep(200);
            const double low = reach();
            if (low <= 0.0 || flash <= low)
                return "U didn't switch the headlights on, or Y didn't flash them";
            press(Qt::Key_U);
            if (reach() != 0.0)
                return "U didn't switch the headlights off";
            const PlayerSettings before = scene.settings();
            PlayerSettings mine = before;
            mine.keys = rebindKey(mine.keys, KeyAction::Headlights, 0, "KeyJ");
            scene.changeSettings(mine);
            press(Qt::Key_U);
            const double old = reach();
            press(Qt::Key_J);
            QThread::msleep(200);
            const double own = reach();
            press(Qt::Key_J);
            scene.changeSettings(before);
            if (old != 0.0 || own <= 0.0)
                return "the headlights' key couldn't be changed";
        }
        // What the tyres throw up, with the rear ones made to smoke on gravel
        {
            const auto thrown = [&scene](int frames) {
                SceneState seen;
                for (int i = 0; i < frames; i++) {
                    seen = scene.state();
                    QThread::msleep(10);
                }
                return seen.particles;
            };
            scene.forceEffects({.smoke = true, .slide = true, .ground = Surface::Gravel}, false);
            const CarParticles* seen = thrown(40);
            const bool all = seen && !seen->puffs().empty() && !seen->chunks().empty();
            scene.forceEffects({}, false);
            if (!all)
                return "a sliding car throws nothing up";
        }
        // The HUD's circuit map: drawn as the web's, the car moving on it, zoomed round the car by its setting
        {
            const auto* map = window_.overlay()->root()->findChild<QQuickItem*>("hudMap");
            QObject* hud = scene.hud();
            const auto car = [hud] { return hud->property("mapCar").toPointF(); };
            if (!map || map->width() <= 0.0 || map->width() > 300.0 || map->height() > 236.0 ||
                hud->property("mapPath").toString().size() < 100 || hud->property("mapLocal").toBool())
                return "the HUD's circuit map isn't drawn whole";
            const QPointF was = car();
            for (int i = 0; i < 30; i++) {
                scene.state();
                QThread::msleep(10);
            }
            if (car() == was)
                return "the car doesn't move on the HUD's map";
            const PlayerSettings before = scene.settings();
            PlayerSettings zoomed = before;
            zoomed.mapMode = "local";
            scene.changeSettings(zoomed);
            scene.state();
            QCoreApplication::processEvents();
            if (!hud->property("mapLocal").toBool() || map->width() != 204.0 || map->height() != 204.0 ||
                hud->property("mapRotation").toDouble() == 0.0)
                return "the HUD's map didn't zoom round the car by the map mode setting";
            scene.changeSettings(before);
            scene.state();
            QCoreApplication::processEvents();
            if (hud->property("mapLocal").toBool() || map->width() == 204.0)
                return "the HUD's map didn't go back to the whole lap";
        }
        // The warnings, slim by their setting, and as they were
        {
            const auto* notice = window_.overlay()->root()->findChild<QQuickItem*>("wrongWayNotice");
            const PlayerSettings before = scene.settings();
            const double full = notice ? notice->height() : 0.0;
            PlayerSettings slim = before;
            slim.noticeSize = "compact";
            scene.changeSettings(slim);
            if (!notice || full != 36.0 || notice->height() != 28.0)
                return "the HUD's warnings didn't slim down by their setting";
            scene.changeSettings(before);
            if (notice->height() != full)
                return "the HUD's warnings didn't go back to their full size";
        }
        // A setting changed while driving reaches the car (none is saved: the self-test keeps no file)
        {
            const PlayerSettings before = scene.settings();
            const auto aidsNow = [&scene] {
                const std::optional<DriveState> car = scene.liveState();
                return car ? std::optional(car->aids) : std::nullopt;
            };
            const std::optional<AidLevels> was = aidsNow();
            PlayerSettings changed = before;
            changed.assistPreset = before.assistPreset == "assisted" ? "pro" : "assisted";
            changed.audio.volume = 0.5;
            scene.changeSettings(changed);
            for (int i = 0; i < 20; i++) {
                scene.state();
                QThread::msleep(10);
            }
            const std::optional<AidLevels> now = aidsNow();
            if (!was || !now || (now->traction == was->traction && now->abs == was->abs))
                return "an aid preset chosen while driving didn't reach the car";
            // The Garage's ABS dial reaches the car, and stays through another setting's change
            const int abs = now->abs == 4 ? 5 : 4;
            QMetaObject::invokeMethod(scene.garage(), "setValue", Q_ARG(QString, "absLevel"), Q_ARG(double, abs));
            changed.audio.volume = 0.6;
            scene.changeSettings(changed);
            for (int i = 0; i < 20; i++) {
                scene.state();
                QThread::msleep(10);
            }
            const std::optional<AidLevels> dialled = aidsNow();
            if (!dialled || dialled->abs != abs || dialled->traction != now->traction)
                return "the Garage's ABS dial didn't stay on the car";
            scene.changeSettings(before);
        }
        // Esc pauses, with the menu on Resume; Grid start puts the car back where it began, and it goes on
        press(Qt::Key_Escape);
        if (!scene.paused() || scene.menuChoice() != 0)
            return "Esc didn't open the pause menu";
        press(Qt::Key_Down);
        if (scene.menuChoice() != 1)
            return "the pause menu doesn't move";
        press(Qt::Key_Return);
        for (int i = 0; i < 30; i++) {
            scene.state();
            QThread::msleep(10);
        }
        const Vec3 back = scene.state().camera.position;
        const double off = std::hypot(double{back[0] - onGrid[0]}, double{back[1] - onGrid[1]}, double{back[2] - onGrid[2]});
        if (scene.paused() || off > 3.0)
            return "Grid start didn't put the car back on the grid";
        driveStats_ = scene.driveStats();
        scene.setLive(false);
        if (scene.live() || scene.autopilot())
            return "the car didn't stop being driven";
    }
    // Goes on while the window changes
    return nullptr;
}

const char* SelfTest::trySeat() {
    SceneControls& scene = window_.scene();
    const auto key = [&](QEvent::Type type, int which, Qt::KeyboardModifiers with = Qt::NoModifier) {
        QKeyEvent event(type, which, with);
        QCoreApplication::sendEvent(&window_, &event);
        scene.state();
    };
    const auto press = [&](int which, Qt::KeyboardModifiers with = Qt::NoModifier) {
        key(QEvent::KeyPress, which, with);
        key(QEvent::KeyRelease, which, with);
    };
    const auto shift = [&](const char* of) { return scene.seatShift().value(of).toDouble(); };
    const PlayerSettings before = scene.settings();
    const QString first = scene.seatName();
    scene.setSeatName("chase");
    press(Qt::Key_C);
    if (scene.seatPanel() || scene.seatName() != "chase_far")
        return "a tap on the camera key didn't change the view";
    key(QEvent::KeyPress, Qt::Key_C);
    if (scene.seatName() != "chase_far")
        return "the camera key changed the view before it was let go";
    QThread::msleep(500);
    scene.state();
    key(QEvent::KeyRelease, Qt::Key_C);
    const auto* panel = window_.overlay()->root()->findChild<QQuickItem*>("seatPanel");
    if (!scene.seatPanel() || scene.seatName() != "cockpit" || panel == nullptr || !panel->isVisible())
        return "the camera key held didn't open the seat's panel in the cockpit";
    if (scene.paused() || !scene.state().frozen)
        return "the car doesn't wait for the seat's panel, or the pause menu is there too";
    window_.overlay()->polish();
    const Vec3 own = scene.state().camera.position;
    press(Qt::Key_Down);
    for (int i = 0; i < 5; i++)
        press(Qt::Key_Right);
    const Vec3 higher = scene.state().camera.position;
    if (std::abs(shift("up") - 0.05) > 1e-9 || std::abs(double{higher[1] - own[1]} - 0.05) > 0.005)
        return "the arrow keys didn't lift the seat by 5 cm";
    press(Qt::Key_Return);
    if (scene.seatsMoved())
        return "Enter didn't put the row back";
    // The mouse, on the forward row's +
    QQuickItem* row = shownItem(window_.overlay()->root(), "seatRow-forwards");
    if (row == nullptr)
        return "the seat's panel has no row for forward";
    const QPointF plus = row->mapToScene(QPointF(row->width() - 26, row->height() / 2));
    for (const auto type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
        const bool down = type == QEvent::MouseButtonPress;
        QMouseEvent event(type, plus, window_.mapToGlobal(plus), Qt::LeftButton,
                          down ? Qt::LeftButton : Qt::NoButton, Qt::NoModifier);
        QCoreApplication::sendEvent(&window_, &event);
    }
    if (scene.seatRow() != 2 || std::abs(shift("forwards") - 0.01) > 1e-9)
        return "the mouse on + didn't move the seat forward";
    press(Qt::Key_R);
    if (scene.seatsMoved())
        return "R didn't put the view back";
    scene.setSeatRow(0);
    press(Qt::Key_Right);
    if (scene.seatName() != "dash")
        return "the panel didn't change to the dash view";
    press(Qt::Key_Escape);
    if (scene.seatPanel() || panel->isVisible() || scene.paused() || scene.state().frozen)
        return "Esc didn't close the seat's panel onto the road";
    // The gamepad: its button tapped, then held; the D-pad picks a row and, held, goes on changing it
    // In the browser's numbers: ✕ 0, ○ 1, □ 2, △ 3, the D-pad's down 13 and right 15
    const auto holding = [](std::size_t button) {
        PadReading out;
        out.buttons.set(button);
        return out;
    };
    const auto pad = [&](const PadReading& reading, unsigned long ms = 0) {
        scene.setGamepad(reading);
        scene.state();
        QThread::msleep(ms);
        scene.state();
    };
    scene.setSeatName("chase");
    pad(holding(3));
    pad({});
    if (scene.seatPanel() || scene.seatName() != "chase_far")
        return "a tap on the camera button didn't change the view";
    pad(holding(3), 500);
    if (!scene.seatPanel() || scene.seatName() != "cockpit")
        return "the camera button held didn't open the seat's panel";
    pad({});
    pad(holding(13));
    pad({});
    pad(holding(15), 350);
    pad(holding(15), 70);
    const double lifted = shift("up");
    if (std::abs(lifted - 0.03) > 1e-9)
        return "the D-pad held didn't go on lifting the seat";
    pad({});
    pad(holding(2));
    if (scene.seatsMoved())
        return "X didn't put the view back";
    pad(holding(1));
    if (scene.seatPanel() || scene.paused())
        return "B didn't close the seat's panel";
    pad({});
    scene.setGamepad(std::nullopt);
    scene.setSeatName("dash");
    // Without the panel: the seat with Alt, how much is seen with [ and ]
    press(Qt::Key_Up, Qt::AltModifier);
    press(Qt::Key_BracketRight);
    if (std::abs(shift("forwards") - 0.01) > 1e-9 || shift("wider") != 1.0 ||
        scene.settings().cockpitFieldOfView)
        return "Alt and the arrows, or ], didn't move the dash view";
    press(Qt::Key_0, Qt::AltModifier);
    if (scene.seatsMoved())
        return "Alt+0 didn't put the view back";
    scene.setSeatName("hood");
    const float usual = scene.state().camera.fieldOfView;
    press(Qt::Key_BracketLeft);
    if (!scene.settings().cockpitFieldOfView)
        return "[ outside the driver's seat didn't set every car's field of view";
    if (scene.state().camera.fieldOfView > usual)
        return "[ made the view wider";
    // The head on its neck and the helmet camera, for a moment of the drive
    scene.setSettings({{"cockpitFovDeg", 0.0}, {"hud.headMovement", "natural"}, {"hud.helmetCam", true}});
    scene.setSeatName("cockpit");
    for (int i = 0; i < 5; i++) {
        QThread::msleep(10);
        const Vec3 at = scene.state().camera.position;
        if (!std::isfinite(at[0] + at[1] + at[2]))
            return "the helmet camera has no place";
    }
    scene.setSeatName(first);
    scene.changeSettings(before);
    return nullptr;
}

const char* SelfTest::tryFlight() {
    SceneControls& scene = window_.scene();
    const auto key = [&](QEvent::Type type, int which, Qt::KeyboardModifiers with = Qt::NoModifier) {
        QKeyEvent event(type, which, with);
        QCoreApplication::sendEvent(&window_, &event);
        scene.state();
    };
    const auto press = [&](int which, Qt::KeyboardModifiers with = Qt::NoModifier) {
        key(QEvent::KeyPress, which, with);
        key(QEvent::KeyRelease, which, with);
    };
    const auto away = [](const Vec3& a, const Vec3& b) {
        return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]);
    };
    /// Some frames later
    const auto fly = [&](int frames = 10) {
        for (int i = 0; i < frames; i++) {
            QThread::msleep(20);
            scene.state();
        }
        return scene.state().camera.position;
    };
    const auto shows = [&](const char* name) {
        return shownItem(window_.overlay()->root(), name) != nullptr;
    };
    const PlayerSettings before = scene.settings();
    const QString first = scene.seatName();
    scene.setAutopilot(false);
    scene.setSeatName("chase");

    const std::optional<std::string> kept = scene.settings().camera;
    // Beside the track, and back, by its key and by the camera's; neither is kept
    press(Qt::Key_F8);
    const Vec3 post = scene.state().camera.position;
    const std::array<double, 3> car = scene.state().carPlace;
    if (scene.seatName() != "tv_side" || std::hypot(post[0] - car[0], post[2] - car[2]) < 6.0)
        return "F8 didn't go to a camera beside the track";
    press(Qt::Key_F8);
    if (scene.seatName() != "chase")
        return "F8 didn't go back to the view before";
    press(Qt::Key_F8);
    press(Qt::Key_C);
    if (scene.seatName() != "chase" || scene.settings().camera != kept)
        return "the camera key didn't go back from the trackside camera, or that was kept";

    press(Qt::Key_F7);
    if (scene.seatName() != "free" || !scene.fliesCamera() || scene.settings().camera != kept)
        return "F7 didn't start the free camera, or it was kept";
    if (!shows("viewHint"))
        return "the free camera's keys aren't said";
    const Vec3 start = fly(3);
    // W flies it, and doesn't touch the car
    key(QEvent::KeyPress, Qt::Key_W);
    const Vec3 ahead = fly();
    if (away(ahead, start) < 0.3 || scene.liveState()->throttle > 0.05)
        return "W doesn't fly the free camera, or drives the car too";
    key(QEvent::KeyRelease, Qt::Key_W);
    fly(25);
    const float low = scene.state().camera.position[1];
    key(QEvent::KeyPress, Qt::Key_Space);
    if (fly()[1] < low + 0.2F)
        return "Space doesn't lift the free camera";
    key(QEvent::KeyRelease, Qt::Key_Space);
    const auto* hud = static_cast<HudModel*>(scene.hud());
    if (hud->inputOff().value("title") != "Free camera" || hud->inputOff().value("how") != "F7 to return")
        return "the HUD doesn't say that the free camera has the controls";
    // Down as far as the ground
    key(QEvent::KeyPress, Qt::Key_Q);
    key(QEvent::KeyPress, Qt::Key_Shift);
    fly(40);
    key(QEvent::KeyRelease, Qt::Key_Shift);
    key(QEvent::KeyRelease, Qt::Key_Q);
    if (const Vec3 at = fly(25); at[1] < scene.state().carPlace[1] - 3.0)
        return "the free camera went through the ground";
    // The mouse: a drag turns it, the wheel its speed, with Alt how wide it sees
    const auto mouse = [&](QEvent::Type type, QPointF at) {
        QMouseEvent event(type, at, window_.mapToGlobal(at), Qt::LeftButton,
                          type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, Qt::NoModifier);
        scene.handle(&event);
    };
    const Vec3 back = scene.state().camera.axes.back;
    mouse(QEvent::MouseButtonPress, {100, 100});
    mouse(QEvent::MouseMove, {200, 100});
    mouse(QEvent::MouseButtonRelease, {200, 100});
    const Vec3 turned = scene.state().camera.axes.back;
    const double angle = std::acos(std::clamp(back[0] * turned[0] + back[2] * turned[2], -1.0F, 1.0F) /
                                   (std::hypot(back[0], back[2]) * std::hypot(turned[0], turned[2])));
    if (std::abs(angle - 0.42) > 0.02)
        return "a drag doesn't turn the free camera";
    const auto roll = [&](int by, Qt::KeyboardModifiers with) {
        QWheelEvent event({100, 100}, window_.mapToGlobal(QPointF(100, 100)), {}, {0, by}, Qt::NoButton, with,
                          Qt::NoScrollPhase, false);
        scene.handle(&event);
    };
    const double speed = scene.freeCamera().speed();
    roll(120, Qt::NoModifier);
    if (std::abs(scene.freeCamera().speed() / speed - 1.18) > 1e-9)
        return "the wheel doesn't change the free camera's speed";
    const float wide = scene.state().camera.fieldOfView;
    roll(-120, Qt::AltModifier);
    press(Qt::Key_BracketRight);
    if (std::abs(scene.state().camera.fieldOfView - wide - 4.0F * 3.14159F / 180.0F) > 1e-3F)
        return "Alt and the wheel, or ], don't widen the free camera's view";
    // A gamepad's sticks and triggers
    PadReading pad;
    pad.leftY = -1.0;
    pad.rightTrigger = 1.0;
    const Vec3 stood = fly(5);
    scene.setGamepad(pad);
    const Vec3 flown = fly();
    if (std::hypot(flown[0] - stood[0], flown[2] - stood[2]) < 0.3 || flown[1] < stood[1] + 0.2F ||
        scene.liveState()->throttle > 0.05)
        return "the gamepad doesn't fly the free camera, or drives the car too";
    pad = {};
    // Up on this stick is the throttle otherwise
    pad.rightX = 1.0;
    pad.rightY = -1.0;
    scene.setGamepad(pad);
    const Vec3 before4 = scene.state().camera.axes.back;
    fly();
    const Vec3 after4 = scene.state().camera.axes.back;
    scene.setGamepad(std::nullopt);
    if (away(before4, after4) < 0.1 || scene.liveState()->throttle > 0.05)
        return "the right stick doesn't turn the free camera, or drives the car too";
    // R beside the car again; the pause menu has the keys; straight over to the trackside, and back at once
    const Vec3 far = scene.state().camera.position;
    press(Qt::Key_R);
    if (away(far, start) < 1.0 || away(scene.state().camera.position, start) > 1.0)
        return "R didn't bring the free camera back to the car";
    scene.setPaused(true);
    if (scene.fliesCamera())
        return "the free camera flies on under the pause menu";
    scene.setPaused(false);
    press(Qt::Key_F8);
    if (scene.seatName() != "tv_side")
        return "F8 doesn't go from the free camera to the trackside";
    press(Qt::Key_F7);
    press(Qt::Key_F7);
    if (scene.seatName() != "chase")
        return "the view before both cameras didn't come back";
    // Once left the keys are the car's again
    key(QEvent::KeyPress, Qt::Key_W);
    fly();
    const bool drives = scene.liveState()->throttle > 0.05;
    key(QEvent::KeyRelease, Qt::Key_W);
    if (!drives || !hud->inputOff().isEmpty())
        return "after the free camera W doesn't drive, or the HUD still speaks of it";
    // Kept once chosen as the player's view; then its key has nowhere to go back to
    scene.setSeatName("tv_side");
    press(Qt::Key_F8);
    if (scene.seatName() != "tv_side" || scene.settings().camera != "tv_side")
        return "the trackside camera can't be the player's view";
    press(Qt::Key_F7);
    press(Qt::Key_F8);
    press(Qt::Key_C);
    if (scene.seatName() == "tv_side")
        return "back at the player's own trackside view by its key, the camera key changes nothing";
    scene.setSeatName("tv_side");
    // It flies on in a replay, but not after it
    press(Qt::Key_F7);
    if (!scene.openReplay() || scene.seatName() != "free")
        return "a replay doesn't open in the free camera";
    scene.closeReplay();
    if (scene.seatName() != "tv_side")
        return "the free camera is still there after the replay";
    // A new run starts in the player's own view
    press(Qt::Key_F7);
    scene.restart();
    if (scene.seatName() != "tv_side")
        return "a new run began in the free camera";
    scene.setSeatName(first);
    scene.changeSettings(before);
    return nullptr;
}

const char* SelfTest::tryMfd() {
    SceneControls& scene = window_.scene();
    auto* mfd = qobject_cast<MfdModel*>(scene.mfd());
    if (mfd == nullptr)
        return "there is no in-car menu";
    const PlayerSettings before = scene.settings();
    // The test panel lies over the menu in a small window
    window_.overlay()->root()->setProperty("dev", false);
    const auto press = [&](int which, const QString& typed = {}, bool again = false) {
        QKeyEvent down(QEvent::KeyPress, which, Qt::NoModifier, typed, again);
        QCoreApplication::sendEvent(&window_, &down);
        scene.state();
        if (again)
            return;
        QKeyEvent up(QEvent::KeyRelease, which, Qt::NoModifier, typed);
        QCoreApplication::sendEvent(&window_, &up);
        scene.state();
    };
    const auto settled = [&] {
        for (int i = 0; i < 4; i++)
            window_.overlay()->polish();
    };
    // Once the car has said how its dials are
    const auto value = [&](int row) { return mfd->values().value(row).toMap().value("text").toString(); };
    const auto* panel = window_.overlay()->root()->findChild<QQuickItem*>("mfd");
    if (panel == nullptr || !panel->isVisible() || !mfd->folded())
        return "the in-car menu isn't there, closed, at the start";
    press(Qt::Key_Down);
    if (mfd->folded())
        return "a dial key didn't open the in-car menu";
    if (mfd->tab() != "info" || mfd->sheet() != "rel")
        return "the press that opens the in-car menu did more";
    press(Qt::Key_Right);
    settled();
    if (mfd->sheet() != "stnd" || scene.settings().mfdSheet != "stnd")
        return "the right arrow didn't show the next sheet, or it isn't kept";
    press(Qt::Key_Right);
    scene.state();
    settled();
    if (mfd->tyres().value("corners").toList().size() != 4 ||
        shownItem(window_.overlay()->root(), "mfdHeat") == nullptr)
        return "the tyres' sheet shows no tyres";
    press(Qt::Key_Return);
    settled();
    if (mfd->tab() != "car" || mfd->row() != 0 || mfd->dials().size() < 3)
        return "Enter didn't show the car's dials";
    const QString bias = value(0);
    press(Qt::Key_Right);
    const QString turned = value(0);
    press(Qt::Key_Left);
    if (turned == bias && value(0) == bias)
        return "the arrows didn't turn the brake bias";
    // Held, a dial key goes on: the traction control's to the end, then off again
    press(Qt::Key_Down);
    if (mfd->row() != 1)
        return "the down arrow didn't go to the next dial";
    for (int i = 0; i < 15; i++)
        press(Qt::Key_Left, {}, true);
    const bool off = mfd->values().value(1).toMap().value("off").toBool();
    press(Qt::Key_Right, {}, true);
    press(Qt::Key_Right, {}, true);
    if (!off || value(1) != "2" || scene.settings().keys.empty())
        return "the arrows held didn't turn the traction control";
    if (const auto* hud = qobject_cast<HudModel*>(scene.hud());
        scene.state(), hud->electronics().value(0).toMap().value("value").toString() != "2")
        return "the HUD doesn't show the traction control's new level";
    settled();
    // The mouse, on a row and on a tab
    const auto click = [&](QQuickItem* item, double across) {
        const QPointF at = item->mapToScene(QPointF(item->width() * across, item->height() / 2));
        for (const auto type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
            QMouseEvent event(type, at, window_.mapToGlobal(at), Qt::LeftButton,
                              type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton,
                              Qt::NoModifier);
            QCoreApplication::sendEvent(&window_, &event);
        }
    };
    QQuickItem* row = shownItem(window_.overlay()->root(), "mfdDial-2");
    if (row == nullptr)
        return "the in-car menu draws no third dial";
    click(row, 0.3);
    if (mfd->row() != 2)
        return "a click on a dial didn't go to it";
    // A preset puts its dials on, and says so
    mfd->choosePreset(1);
    if (mfd->notice().value("name").toString().isEmpty() ||
        value(static_cast<int>(mfd->dials().size()) - 1) != mfd->notice().value("name").toString())
        return "a preset of the dials wasn't put on";
    QQuickItem* tab = shownItem(window_.overlay()->root(), "mfdTab-info");
    if (tab == nullptr)
        return "the in-car menu draws no Info tab";
    click(tab, 0.5);
    if (mfd->tab() != "info")
        return "a click on a tab didn't show it";
    press(Qt::Key_O);
    if (!mfd->folded())
        return "O didn't close the in-car menu";
    // The gamepad: ○ (1) tapped goes on by a tab, held it closes; the D-pad's right is 15
    const auto pad = [&](std::optional<std::size_t> button, unsigned long ms = 0) {
        PadReading reading;
        if (button)
            reading.buttons.set(*button);
        scene.setGamepad(reading);
        scene.state();
        QThread::msleep(ms);
        scene.state();
    };
    pad({});
    pad(15);
    pad({});
    if (mfd->folded() || mfd->sheet() != "tyre")
        return "the D-pad didn't open the in-car menu";
    pad(1);
    pad({});
    if (mfd->tab() != "car")
        return "the menu's button didn't go to the next tab";
    pad(1, 500);
    if (!mfd->folded())
        return "the menu's button held didn't close it";
    pad({});
    if (!mfd->folded() || scene.paused())
        return "letting go of the menu's button did something";
    // With the HUD off there is no menu to work
    press(Qt::Key_H);
    press(Qt::Key_Down);
    const bool deaf = mfd->folded() && !scene.hudShown();
    press(Qt::Key_H);
    if (!deaf)
        return "the in-car menu took a key with the HUD off";
    // It closes by itself, when that is asked for
    scene.setSettings({{"hud.mfdAutoCollapse", true}});
    press(Qt::Key_Down);
    if (mfd->folded())
        return "the in-car menu didn't open again";
    if (const auto car = scene.liveState())
        mfd->update(*car, 0, 1e15, {}, LapDeltaTracker(1000.0), 1000.0);
    if (!mfd->folded())
        return "the in-car menu didn't close by itself";
    scene.setGamepad(std::nullopt);
    scene.changeSettings(before);
    window_.overlay()->root()->setProperty("dev", true);
    return nullptr;
}

bool SelfTest::driveUntil(double seconds, const std::function<bool(const DriveState&)>& so) {
    SceneControls& scene = window_.scene();
    QElapsedTimer clock;
    clock.start();
    while (clock.elapsed() < static_cast<qint64>(seconds * 1000.0)) {
        scene.state();
        QCoreApplication::processEvents();
        if (const auto car = scene.liveState(); car && so(*car)) {
            // What is shown was told of the state before
            scene.state();
            return true;
        }
        QThread::msleep(10);
    }
    return false;
}

const char* SelfTest::tryBlade() {
    SceneControls& scene = window_.scene();
    const auto* hud = qobject_cast<HudModel*>(scene.hud());
    QQuickItem* root = window_.overlay()->root();
    const auto text = [&](const char* name) {
        const QQuickItem* item = visibleItem(root, name);
        return item != nullptr ? item->property("text").toString() : QString();
    };
    // Two moments: what the HUD shows may be a step older than the car's state
    const auto fuel = [](double kg) { return QString::fromStdString(js::toFixed(kg, 1)); };
    const auto agrees = [&](const DriveState& car) {
        return text("hudFuel") == fuel(car.fuel) &&
               text("hudTyreTemp") == QString::fromStdString(js::text(car.tyres[0].temp)) + QChar(0xb0);
    };
    if (!driveUntil(3.0, agrees) || !text("hudFuelLaps").endsWith(" laps") ||
        !text("hudTyreLife").startsWith("Life ") || text("hudCompound").isEmpty())
        return "the HUD's tyres or fuel aren't the car's";
    if (hud->sectors().size() != 3 || visibleItem(root, "hudSector") == nullptr ||
        visibleItem(root, "hudDial") == nullptr)
        return "the HUD has no sectors or no electronics";
    const PlayerSettings before = scene.settings();
    PlayerSettings warm = before;
    warm.temperatureUnit = "f";
    scene.changeSettings(warm);
    const bool warmer = driveUntil(3.0, [&](const DriveState& car) {
        const double shown = text("hudTyreTemp").chopped(1).toDouble();
        return std::abs(shown - (car.tyres[0].temp * 1.8 + 32.0)) <= 2.0;
    });
    scene.changeSettings(before);
    return warmer ? nullptr : "the HUD's tyres aren't shown in Fahrenheit";
}

/// The last of two laps' telemetry, 1:20 that doesn't count against the best, 1:30: opened from the lap's
/// card, looked at with the arrow keys, and the laps chosen
const char* SelfTest::tryTelemetry(const LapSummary& last) {
    SceneControls& scene = window_.scene();
    QQuickItem* root = window_.overlay()->root();
    auto* hud = qobject_cast<HudModel*>(scene.hud());
    auto* model = qobject_cast<TelemetryModel*>(scene.telemetry());
    hud->tellOf(last);
    hud->setLapOpen(true);
    QQuickItem* opener = visibleItem(root, "lapAnalyser");
    if (opener == nullptr || !QMetaObject::invokeMethod(opener, "clicked"))
        return "the lap's card has no way to its telemetry";
    hud->closeLap();
    QCoreApplication::sendPostedEvents();
    const auto* page = root->findChild<QQuickItem*>("telemetryScreen");
    if (page == nullptr || !page->isVisible() || !scene.paused())
        return "the lap's card didn't open its telemetry, with the drive waiting";
    window_.overlay()->polish();
    const auto text = [&](const char* name) {
        const QQuickItem* item = visibleItem(root, name);
        return item != nullptr ? item->property("text").toString() : QString();
    };
    const auto label = [&](const QString& id) {
        for (const QVariant& lap : model->laps())
            if (lap.toMap()["id"] == id)
                return lap.toMap()["label"].toString();
        return QString();
    };
    if (model->laps().size() != 2 ||
        label(model->reference()) != QString::fromUtf8("Personal best · 1:30.000") ||
        !label(model->compared()).endsWith(QString::fromUtf8("Invalid · 1:20.000")) ||
        visibleItem(root, "telemetryCompared") == nullptr)
        return "the telemetry page doesn't have the last lap against the best";
    if (visibleItem(root, "telemetryChannel") == nullptr || model->page()["channels"].toList().size() != 6)
        return "the telemetry page has no lines";
    // Along the lap with the arrows, and back to nothing looked at
    QQuickItem* charts = visibleItem(root, "telemetryCharts");
    if (charts == nullptr || !text("telemetryPlace").isEmpty())
        return "the telemetry page looks at a place before anybody asked";
    charts->forceActiveFocus();
    pressKey(Qt::Key_Right);
    pressKey(Qt::Key_Right);
    pressKey(Qt::Key_Right);
    pressKey(Qt::Key_Left);
    if (model->cursor() != 1 || !text("telemetryPlace").startsWith("At "))
        return "the arrows don't go along the lap";
    pressKey(Qt::Key_Left);
    pressKey(Qt::Key_Left);
    if (model->cursor() != 0 || !charts->hasActiveFocus())
        return "the arrows go past the lap's start";
    model->setCompared(model->reference());
    if (model->compared() != "best" || model->page()["delta"] != QString::fromUtf8("±0.000 s") ||
        model->cursor() != -1)
        return "a lap against itself isn't even";
    pressKey(Qt::Key_Escape);
    QCoreApplication::sendPostedEvents();
    if (page->isVisible() || !scene.paused() || !model->laps().isEmpty())
        return "Esc didn't close the telemetry onto the pause menu";
    scene.setPaused(false);
    return nullptr;
}

const char* SelfTest::tryKeptLaps(bool alone) {
    SceneControls& scene = window_.scene();
    const auto* hud = qobject_cast<HudModel*>(scene.hud());
    const LapOwnerKey owner = scene.lapOwner();
    const QTemporaryDir folder;
    if (owner.trackId.empty() || !folder.isValid())
        return "the laps have no circuit or folder to be kept for";
    const LapFiles files(folder.path().toStdString());
    const PlayerSettings before = scene.settings();
    const auto done = [&](const char* problem) {
        scene.setPaused(false);
        scene.useRecord(std::nullopt);
        scene.useLaps(std::nullopt);
        scene.changeSettings(before);
        return problem;
    };
    // Round the circuit at an even pace
    const double length = scene.track().length();
    const auto lapOf = [&](double time) {
        LapRecorder::Lap lap;
        LapRecording& r = lap.recording;
        r.trackId = owner.trackId;
        r.vehicle = owner.vehicle;
        r.modCar = owner.modCar;
        r.mod = !owner.modCar.empty();
        r.driverName = "Driver";
        r.driverCode = "DRV";
        r.time = time;
        r.sectors = {time / 3.0, time / 3.0, time / 3.0};
        r.conditions = scene.lapConditions();
        r.recordedAt = 1000.0 + time;
        r.trackLength = length;
        for (double t = 0.0; t <= time / 1000.0; t += 0.05) {
            r.data.resize(r.data.size() + kLapStride);
            double* sample = &r.data[r.data.size() - kLapStride];
            sample[kLapTime] = t;
            sample[kLapPlace] = t * 1000.0 / time * length;
            sample[kLapQw] = 1.0;
        }
        lap.summary.valid = true;
        lap.summary.time = time;
        return lap;
    };
    const auto comparesWith = [&](std::optional<double> time) {
        return driveUntil(3.0,
                          [&, time](const DriveState&) { return hud->bestLap().referenceLap() == time; });
    };

    scene.useLaps(files);
    if (!comparesWith(std::nullopt))
        return done("a best lap is known where none was driven");
    if (!alone) {
        scene.keepLap(lapOf(90000.0));
        scene.waitForLap();
        return done(files.latest(owner) ? "a lap among other cars is kept" : nullptr);
    }
    scene.useRecord(DriverRecord(folder.path().toStdString()));
    if (!scene.personalBest().isEmpty())
        return done("the title has a best lap where none was driven");
    scene.keepLap(lapOf(90000.0));
    scene.waitForLap();
    LapRecorder::Lap cut = lapOf(80000.0);
    cut.summary.valid = false;
    scene.keepLap(cut);
    scene.waitForLap();
    const auto best = files.best(owner, scene.lapConditions());
    const auto latest = files.latest(owner);
    if (!best || best->time != 90000.0 || best->setup.empty() || !latest || latest->time != 80000.0)
        return done("a lap just driven isn't kept");
    if (!comparesWith(90000.0))
        return done("the HUD doesn't compare with the lap just driven");
    if (const char* problem = tryTelemetry(cut.summary))
        return done(problem);
    // As after a restart of the program, and with another kind of lap and back
    scene.useLaps(std::nullopt);
    scene.useLaps(files);
    if (!comparesWith(90000.0))
        return done("the best lap isn't there after a restart");
    // Both laps are in their files too
    auto* telemetry = qobject_cast<TelemetryModel*>(scene.telemetry());
    scene.openTelemetry();
    const QVariantList kept = telemetry->laps();
    telemetry->close();
    if (kept.size() != 2 || kept[0].toMap()["label"] != QString::fromUtf8("Personal best · 1:30.000") ||
        !telemetry->laps().isEmpty())
        return done("the telemetry page doesn't have the kept laps");
    // The title and the circuits' browser have it, and the totals what was driven until the pause
    scene.waitForLap();
    const QVariantMap own = scene.personalBest();
    if (own.value("time").toString() != "1:30.000" || own.value("older").toBool())
        return done("the title doesn't have the best lap");
    auto* circuits = qobject_cast<BrowserModel*>(scene.circuitBrowser());
    circuits->reset();
    const QVariantList bests = circuits->detail().value("bests").toList();
    if (circuits->cards().value(circuits->selectedId()).toMap().value("best").toMap() !=
        bests.value(0).toMap())
        return done("the circuit's card doesn't have its page's best lap");
    if (bests.size() != 1 || bests.at(0).toMap().value("time").toString() != "1:30.000" ||
        !bests.at(0).toMap().value("own").toBool())
        return done("the circuit's page doesn't have the best lap");
    scene.setPaused(true);
    const DriverRecord again(folder.path().toStdString());
    if (again.stats().distance != 2.0 * length || !(again.stats().driven >= 1.0) ||
        again.stats().cars.size() != 1 || again.stats() != scene.record()->stats())
        return done("what was driven isn't in the driver's totals");
    scene.setPaused(false);
    PlayerSettings other = before;
    other.realism = before.realism == "full" ? "standard" : "full";
    scene.changeSettings(other);
    if (!comparesWith(std::nullopt))
        return done("the best lap of another realism is compared with");
    scene.changeSettings(before);
    if (!comparesWith(90000.0))
        return done("the best lap doesn't come back with its realism");
    return done(nullptr);
}

LapRecorder::Lap SelfTest::ghostLap(double metres, double time) {
    SceneControls& scene = window_.scene();
    const LapOwnerKey owner = scene.lapOwner();
    const SceneState now = scene.state();
    const auto car = scene.liveState();
    const double height = now.carPlace[1] - (car ? car->times.now / 1000.0 : 0.0);
    const Vec3& back = now.camera.axes.back;
    const double level = std::hypot(back[0], back[2]);
    LapRecorder::Lap lap;
    LapRecording& r = lap.recording;
    r.trackId = owner.trackId;
    r.vehicle = owner.vehicle;
    r.modCar = owner.modCar;
    r.mod = !owner.modCar.empty();
    r.driverName = "Driver";
    r.driverCode = "DRV";
    r.time = time;
    r.sectors = {time / 3.0, time / 3.0, time / 3.0};
    r.conditions = scene.lapConditions();
    r.geometry = trackGeometryKey(scene.track());
    for (double t = 0.0; t <= time / 1000.0; t += 0.05) {
        r.data.resize(r.data.size() + kLapStride);
        double* sample = &r.data[r.data.size() - kLapStride];
        sample[kLapTime] = t;
        sample[kLapPlace] = t;
        sample[kLapX] = now.carPlace[0] - back[0] / level * metres;
        sample[kLapY] = height + t;
        sample[kLapZ] = now.carPlace[2] - back[2] / level * metres;
        sample[kLapQw] = 1.0;
    }
    lap.summary.valid = true;
    lap.summary.time = time;
    return lap;
}

void SelfTest::raceAnothersGhost() {
    LapRecording lap = ghostLap(25.0, 600000.0).recording;
    lap.modCar = kCopiedCar;
    window_.scene().raceGhost(QString::fromStdString(
        writeGhostFile(std::filesystem::path(ghostFolder_.path().toStdString()), lap).string()));
}

const char* SelfTest::tryGhost() {
    SceneControls& scene = window_.scene();
    const LapOwnerKey owner = scene.lapOwner();
    const QTemporaryDir folder;
    if (owner.trackId.empty() || !folder.isValid())
        return "the ghost has no circuit or folder for its laps";
    const std::filesystem::path place = folder.path().toStdString();
    const PlayerSettings before = scene.settings();
    scene.useLaps(LapFiles(place / "laps"));
    scene.setGhostFolders({.exports = place, .imports = {place}});
    const auto done = [&](const char* problem) {
        scene.raceGhost({});
        scene.useLaps(std::nullopt);
        scene.setGhostFolders({});
        scene.changeSettings(before);
        return problem;
    };
    const auto ghostIn = [](const SceneState& state) -> const FieldCar* {
        for (const FieldCar& car : state.others)
            if (car.ghost)
                return &car;
        return nullptr;
    };

    if (ghostIn(scene.state()) != nullptr)
        return done("there is a ghost before any lap");
    scene.keepLap(ghostLap(25.0, 90000.0));
    const double base = scene.ghostCar().lap() != nullptr ? scene.ghostCar().lap()->at(0, kLapY) : 0.0;
    if (!driveUntil(5.0, [&](const DriveState& car) {
            const SceneState seen = scene.state();
            const FieldCar* ghost = ghostIn(seen);
            const LapRecording* lap = scene.ghostCar().lap();
            if (ghost == nullptr || lap == nullptr)
                return false;
            const double time = car.times.now / 1000.0;
            const double away =
                std::hypot(lap->at(0, kLapX) - seen.carPlace[0], base + time - seen.carPlace[1],
                           lap->at(0, kLapZ) - seen.carPlace[2]);
            return std::abs(ghost->place[1] - base - time) < 0.5 &&
                   std::abs(double{*ghost->ghost} - kGhostOpacity * ghostFade(away)) < 0.05;
        }))
        return done("the best lap's ghost isn't where it was driven at this time of the lap");
    scene.waitForLap();
    scene.setSettings({{"ghost", false}});
    if (ghostIn(scene.state()) != nullptr)
        return done("the ghost is there though its setting is off");

    // Out to a file and in again, which brings it back; then a better lap leaves it
    auto* hud = qobject_cast<HudModel*>(scene.hud());
    hud->tellOf(ghostLap(25.0, 90000.0).summary);
    hud->setLapOpen(true);
    QQuickItem* saver = visibleItem(window_.overlay()->root(), "lapSaver");
    if (saver == nullptr || !QMetaObject::invokeMethod(saver, "clicked"))
        return done("the lap's card can't save it");
    hud->closeLap();
    const QVariantList files = scene.ghostFiles();
    if (files.size() != 1)
        return done("the lap wasn't saved as a ghost's file");
    const QString file = files[0].toMap()["id"].toString();
    if (!scene.raceGhost(file) || !scene.settings().ghost || scene.ghostChoice() != file)
        return done("the ghost's file isn't raced");
    scene.keepLap(ghostLap(25.0, 80000.0));
    scene.waitForLap();
    if (scene.ghostCar().lap() == nullptr || scene.ghostCar().lap()->time != 90000.0)
        return done("a better lap took the chosen ghost's place");
    // Another circuit's isn't taken
    LapRecording other = ghostLap(25.0, 70000.0).recording;
    other.trackId = "elsewhere";
    if (scene.raceGhost(QString::fromStdString(writeGhostFile(place / "other", other).string())) ||
        scene.raceGhost(QString::fromStdString((place / "none.json").string())) ||
        scene.ghostChoice() != file)
        return done("another circuit's lap, or none, is raced");
    // The best again
    if (!scene.raceGhost({}))
        return done("the best lap's ghost can't be chosen");
    if (!driveUntil(3.0, [&](const DriveState&) {
            return scene.ghostCar().lap() != nullptr && scene.ghostCar().lap()->time == 80000.0;
        }))
        return done("the best lap's ghost doesn't come back");
    // Not on top of the player's own car
    scene.keepLap(ghostLap(0.0, 60000.0));
    scene.waitForLap();
    if (scene.ghostCar().lap()->time != 60000.0)
        return done("a better lap doesn't become the ghost");
    return done(nullptr);
}

const char* SelfTest::tryInputs() {
    SceneControls& scene = window_.scene();
    const auto* hud = qobject_cast<HudModel*>(scene.hud());
    QQuickItem* root = window_.overlay()->root();
    const auto shows = [&](const char* name) { return visibleItem(root, name) != nullptr; };
    const auto text = [&](const char* name) {
        const QQuickItem* item = visibleItem(root, name);
        return item != nullptr ? item->property("text").toString() : QString();
    };
    const auto here = [](auto&& holds) { return [holds](const DriveState&) { return holds(); }; };
    const PlayerSettings before = scene.settings();

    // The pedals and the steering
    if (!driveUntil(3.0, [&](const DriveState& car) {
            return shows("hudTrace") && std::abs(hud->pedals()["throttle"].toDouble() - car.throttle) < 0.2 &&
                   hud->trace().draw(hud->traceNow(), 216.0).lines.size() >= 3 &&
                   text("hudSteerAngle").endsWith(QChar(0xb0));
        }))
        return "the HUD's inputs aren't the car's";

    // The rows of the HUD's settings
    const auto* bar = visibleItem(root, "hudBlade");
    const double usual = bar != nullptr ? bar->mapRectToScene(bar->boundingRect()).width() : 0.0;
    scene.setSettings({{"hud.scale", 1.25}, {"hud.deltaBar", false}, {"hud.showFps", true}});
    const bool changed =
        driveUntil(3.0, here([&] {
                       const double now =
                           bar != nullptr ? bar->mapRectToScene(bar->boundingRect()).width() : 0.0;
                       return std::abs(now - usual * 1.25) < 1.0 && !shows("hudDeltaBar") &&
                              shows("hudFrameRate") && hud->frameRate().endsWith(" FPS");
                   }));
    scene.changeSettings(before);
    if (!changed)
        return "the HUD's size, delta bar or frame rate doesn't follow the settings";
    if (!driveUntil(3.0, here([&] { return shows("hudDeltaBar") && !shows("hudFrameRate"); })))
        return "the HUD doesn't go back to the usual settings";

    // A steering wheel's force in the inputs' place, and its suggestion taken
    scene.pretendForce(ForceReading{.force = -0.5, .clips = true, .peak = 0.8, .suggested = 0.7});
    const bool meter = driveUntil(3.0, here([&] {
                                      return text("hudForce") == "-50%" &&
                                             text("hudForceClips") == "Clipping" && !shows("hudTrace");
                                  }));
    scene.setSettings({{"hud.inputTrace", true}});
    const bool both = driveUntil(3.0, here([&] { return shows("hudForce") && shows("hudTrace"); }));
    QQuickItem* take = visibleItem(root, "hudTakeForce");
    const bool asked = take != nullptr && take->property("text").toString() == "Set this car to 70%" &&
                       QMetaObject::invokeMethod(take, "clicked");
    const bool taken = scene.carForce()["gain"].toDouble() == 0.7 && scene.carForces() == 1 &&
                       scene.settings().wheel.ffbGain == before.wheel.ffbGain;
    scene.setCarForce("minForce", 0.1);
    const bool own = scene.carForce()["minForce"].toDouble() == 0.1;
    scene.clearCarForce();
    const bool cleared = scene.carForce().isEmpty() && scene.carForces() == 0;
    scene.pretendForce(std::nullopt);
    scene.changeSettings(before);
    if (!meter || !both)
        return "the force's meter doesn't show in the HUD";
    if (!asked || !taken || !own || !cleared)
        return "the force's suggestion doesn't become the car's own";
    return driveUntil(3.0, here([&] { return !shows("hudForce") && shows("hudTrace"); }))
               ? nullptr
               : "the inputs don't come back once the wheel is gone";
}

const char* SelfTest::tryHudEditor(QQuickItem* settings) {
    SceneControls& scene = window_.scene();
    const auto press = [&](int which) {
        for (const auto type : {QEvent::KeyPress, QEvent::KeyRelease}) {
            QKeyEvent event(type, which, Qt::NoModifier);
            QCoreApplication::sendEvent(&window_, &event);
        }
        scene.state();
        QCoreApplication::sendPostedEvents();
    };
    QQuickItem* root = window_.overlay()->root();
    auto* editor = root->findChild<QQuickItem*>("hudEditor");
    const QVariant row = QVariantMap{{"id", "editLayout"}};
    const auto open = [&] {
        QMetaObject::invokeMethod(settings, "act", Q_ARG(QVariant, row));
        QCoreApplication::sendPostedEvents();
        return editor->isVisible() && !settings->isVisible() && scene.settingsOpen();
    };
    if (editor == nullptr || !open())
        return "Edit layout didn't open the HUD's editor in the settings' place";
    QQuickItem* plate = shownItem(root, "minimalPlate");
    QQuickItem* frame = visibleItem(editor, "hudFrame-bottom-center");
    if (plate == nullptr || !plate->isVisible() || frame == nullptr ||
        visibleItem(editor, "hudFrame-top-right") != nullptr)
        return "the HUD's editor doesn't frame what the layout shows";
    const auto placed = [plate] {
        return plate->mapRectToScene(QRectF(0.0, 0.0, plate->width(), plate->height()));
    };
    const auto measure = [&] {
        QMetaObject::invokeMethod(scene.hudEditor(), "measure", Q_ARG(QQuickItem*, editor));
    };
    // From where the layout has it now: the window may still be changing size
    const auto lifted = [&] { return plate->y() + plate->height() - placed().bottom(); };
    const QRectF before = placed();
    if (std::abs(frame->x() + 4.0 - before.x()) > 3.0 ||
        std::abs(frame->height() - 8.0 - before.height()) > 3.0)
        return "the HUD's editor doesn't frame a panel where it is";
    // Taken up, moved and made bigger by the keys, put down, and kept
    frame->forceActiveFocus();
    press(Qt::Key_Return);
    for (int i = 0; i < 3; i++) {
        press(Qt::Key_Up);
        measure();
    }
    if (std::abs(lifted() - 24.0) > 0.6)
        return "the arrows don't move the panel taken up";
    press(Qt::Key_E);
    if (std::abs(placed().width() / before.width() - 1.05) > 0.001 || std::abs(lifted() - 24.0) > 0.6)
        return "E doesn't size the panel taken up about its corner";
    press(Qt::Key_Escape);
    if (!editor->isVisible())
        return "Esc closed the HUD's editor with a panel taken up";
    press(Qt::Key_Escape);
    const HudParts kept = scene.settings().hudParts;
    if (editor->isVisible() || !settings->isVisible() || !kept.contains("bare") ||
        kept.at("bare").size() != 1 || kept.at("bare").at("bottom-center").scale != 1.05 ||
        kept.at("bare").at("bottom-center").y >= 0.0)
        return "the HUD's editor didn't keep the panel's place, or give the settings back";
    // Hidden it is drawn faint, and dropped at Cancel it is as it was
    if (!open())
        return "the HUD's editor didn't open again";
    frame->forceActiveFocus();
    press(Qt::Key_Y);
    if (plate->opacity() != 0.28)
        return "Y doesn't hide the panel under the cursor";
    QMetaObject::invokeMethod(shownItem(editor, "hudEditorCancel"), "clicked");
    QCoreApplication::sendPostedEvents();
    if (editor->isVisible() || plate->opacity() != 1.0 || scene.settings().hudParts != kept)
        return "Cancel in the HUD's editor kept the change";
    // And all put back
    if (!open())
        return "the HUD's editor didn't open a third time";
    QMetaObject::invokeMethod(shownItem(editor, "hudEditorResetAll"), "clicked");
    QMetaObject::invokeMethod(shownItem(editor, "hudEditorDone"), "clicked");
    QCoreApplication::sendPostedEvents();
    if (!scene.settings().hudParts.empty() || std::abs(lifted()) > 0.1)
        return "Reset layout didn't put the panels back";
    return nullptr;
}

const char* SelfTest::tryLayouts() {
    SceneControls& scene = window_.scene();
    auto* hud = qobject_cast<HudModel*>(scene.hud());
    QQuickItem* root = window_.overlay()->root();
    const auto shows = [&](const char* name) { return visibleItem(root, name) != nullptr; };
    const auto text = [&](const char* name) {
        const QQuickItem* item = visibleItem(root, name);
        return item != nullptr ? item->property("text").toString() : QString();
    };
    const auto top = [&](const char* name) {
        const QQuickItem* item = root->findChild<QQuickItem*>(name);
        return item != nullptr ? item->mapRectToScene(item->boundingRect()).top() : -1.0;
    };
    const PlayerSettings before = scene.settings();
    const QString best = hud->best();

    scene.setSettings({{"hud.preset", "trackside"}});
    const bool trackside = driveUntil(3.0, [&](const DriveState&) {
        const QQuickItem* strip = visibleItem(root, "tracksideSession");
        return strip != nullptr && !shows("hudBlade") && text("tracksideSpeed") == hud->speed() &&
               text("tracksideGear") == hud->gear() && text("tracksideLap") == hud->lapWord() &&
               hud->tyreBlocks().size() == 4 && shows("tracksideTyres") &&
               // The notices start under the session, the in-car menu is at the top
               top("hudNotices") >= strip->mapRectToScene(strip->boundingRect()).bottom() &&
               top("mfd") < root->height() / 2.0;
    });
    scene.setSettings({{"hud.preset", "bare"}, {"hud.inputTrace", true}});
    const bool bare = driveUntil(3.0, [&](const DriveState&) {
        return shows("minimalPlate") && !shows("tracksideSession") && text("minimalSpeed") == hud->speed() &&
               text("minimalLap") == hud->lapWord() && hud->revStrip().size() == 12 &&
               !shows("minimalFlag") && shows("hudInputsMiddle") && top("mfd") > root->height() / 2.0;
    });
    // The three with pages: a page asked for shows, and two of them remember it
    QObject* tables = hud->tables();
    const auto page = [&](const char* tab, const char* setting) {
        QQuickItem* item = visibleItem(root, tab);
        if (item == nullptr)
            return false;
        const QPointF at = item->mapToScene(QPointF(item->width() / 2, item->height() / 2));
        for (const auto type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
            QMouseEvent event(type, at, window_.mapToGlobal(at), Qt::LeftButton,
                              type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton,
                              Qt::NoModifier);
            QCoreApplication::sendEvent(&window_, &event);
        }
        QCoreApplication::sendPostedEvents();
        return setting == nullptr ||
               scene.settingValues()[setting].toString() == QString(tab).section('-', 1);
    };
    const auto counted = [&](const char* name, int least) {
        return tables->property(name).toList().size() >= least;
    };
    scene.setSettings({{"hud.preset", "racing-line"}, {"hud.inputTrace", false}});
    const bool racingLine = driveUntil(3.0,
                                       [&](const DriveState&) {
                                           return shows("racingLineCluster") && !shows("minimalPlate") &&
                                                  text("racingLineSpeed") == hud->speed() &&
                                                  text("racingLineGear") == hud->gear() &&
                                                  counted("sectors", 3) && counted("tyres", 4);
                                       }) &&
                            page("racingLineTab-fuel", "desktop.racingLinePage");
    scene.setSettings({{"hud.preset", "endurance"}});
    const bool endurance = driveUntil(3.0,
                                      [&](const DriveState&) {
                                          return shows("enduranceGear") && !shows("racingLineCluster") &&
                                                 text("enduranceSpeed") == hud->speed() &&
                                                 text("enduranceGear") == hud->gear() &&
                                                 text("enduranceClock") == hud->lapClock() &&
                                                 // The in-car menu stands on the pages
                                                 top("mfd") > 0.0 && top("mfd") < top("endurancePage");
                                      }) &&
                           page("enduranceTab-laps", "desktop.endurancePage");
    scene.setSettings({{"hud.preset", "pit-wall"}});
    const bool pitWall =
        driveUntil(3.0,
                   [&](const DriveState&) {
                       return shows("pitWallPlace") && !shows("enduranceGear") &&
                              text("pitWallSpeed") == hud->speed() && text("pitWallGear") == hud->gear() &&
                              text("pitWallClock") == hud->lapClock() && shows("pitWallTyre");
                   }) &&
        page("pitWallTab-damage", nullptr) && !shows("pitWallTyre");
    if (const char* problem = tryGameLayouts()) {
        scene.changeSettings(before);
        return problem;
    }
    if (const char* problem = tryOtherLayouts()) {
        scene.changeSettings(before);
        return problem;
    }
    // Back in the first, after all the others
    scene.setSettings({{"hud.preset", "blade"}, {"hud.inputTrace", false}});
    const bool other = driveUntil(3.0, [&](const DriveState&) { return shows("hudBlade"); });
    const bool kept = hud->best() == best;
    scene.changeSettings(before);
    if (!trackside)
        return "the Trackside layout doesn't show the drive";
    if (!bare)
        return "the Minimal layout doesn't show the drive";
    if (!racingLine)
        return "the Racing line layout doesn't show the drive, or its pages don't change";
    if (!endurance)
        return "the Endurance layout doesn't show the drive, or its pages don't change";
    if (!pitWall)
        return "the Pit wall layout doesn't show the drive, or its pages don't change";
    if (!other || !kept)
        return "changing the layout loses the lap, or Blade doesn't come back";
    return driveUntil(3.0, [&](const DriveState&) { return shows("hudBlade"); }) ? nullptr
                                                                                 : "Blade doesn't come back";
}

const char* SelfTest::tryGameLayouts() {
    SceneControls& scene = window_.scene();
    const auto* hud = qobject_cast<HudModel*>(scene.hud());
    QQuickItem* root = window_.overlay()->root();
    const auto shows = [&](const char* name) { return visibleItem(root, name) != nullptr; };
    const auto text = [&](const char* name) {
        const QQuickItem* item = visibleItem(root, name);
        return item != nullptr ? item->property("text").toString() : QString();
    };
    const auto place = [&](const char* name) {
        const QQuickItem* item = root->findChild<QQuickItem*>(name);
        return item != nullptr ? item->mapRectToScene(item->boundingRect()) : QRectF();
    };
    // A part switched off goes, and comes back
    const auto switched = [&](const char* setting, const char* name) {
        scene.setSettings({{setting, false}});
        const bool gone = driveUntil(3.0, [&](const DriveState&) { return !shows(name); });
        scene.setSettings({{setting, true}});
        return gone && driveUntil(3.0, [&](const DriveState&) { return shows(name); });
    };
    scene.setSettings({{"hud.preset", "touring"}, {"hud.gtLike.revCounter", "digital"}});
    if (!driveUntil(3.0, [&](const DriveState&) {
            return shows("gtCluster") && shows("gtLamps") && shows("gtTimer") && shows("gtTyres") &&
                   shows("gtFuel") && text("gtSpeed") == hud->speed() && text("gtGear") == hud->gear() &&
                   // The notices start under the lap's timer, where that has the middle
                   (place("gtTimer").center().x() > root->width() * 0.6 ||
                    place("hudNotices").top() >= place("gtTimer").bottom());
        }))
        return "the GT-Like layout doesn't show the drive";
    scene.setSettings({{"hud.gtLike.revCounter", "analog"}, {"hud.gtLike.damage", "always"}});
    if (!driveUntil(3.0, [&](const DriveState&) { return !shows("gtSpeed") && shows("gtDamage"); }) ||
        !switched("hud.gtLike.timer", "gtTimer") || !switched("hud.gtLike.cluster", "gtCluster"))
        return "the GT-Like layout's parts don't follow their settings";
    scene.setSettings({{"hud.preset", "formula"}});
    if (!driveUntil(3.0, [&](const DriveState&) {
            return shows("f1Dial") && !shows("gtTimer") && shows("f1Session") &&
                   text("f1Speed") == hud->speed() && text("f1Gear") == hud->gear() &&
                   text("f1Clock") == hud->lapClock() && text("f1Fuel") != "0.0";
        }))
        return "the F1-Like layout doesn't show the drive";
    scene.setSettings({{"hud.preset", "gt-sim"}});
    if (!driveUntil(3.0, [&](const DriveState&) {
            return shows("accCluster") && !shows("f1Dial") && shows("accTyres") && shows("accSession") &&
                   text("accSpeed") == hud->speed() && text("accGear") == hud->gear() &&
                   text("accClock") == hud->lapClock() &&
                   // The in-car menu is at the left
                   place("mfd").center().x() < root->width() / 2.0;
        }))
        return "the ACC-Like layout doesn't show the drive";
    if (!switched("hud.gtSim.show.tyres", "accTyres") || !switched("hud.gtSim.show.timing", "accTiming"))
        return "the ACC-Like layout's parts don't follow their settings";
    return nullptr;
}

const char* SelfTest::tryOtherLayouts() {
    SceneControls& scene = window_.scene();
    auto* hud = qobject_cast<HudModel*>(scene.hud());
    const HudOthers& others = hud->otherModel();
    QQuickItem* root = window_.overlay()->root();
    const auto shows = [&](const char* name) { return visibleItem(root, name) != nullptr; };
    const auto text = [&](const char* name) {
        const QQuickItem* item = visibleItem(root, name);
        return item != nullptr ? item->property("text").toString() : QString();
    };
    const auto place = [&](const char* name) {
        const QQuickItem* item = root->findChild<QQuickItem*>(name);
        return item != nullptr ? item->mapRectToScene(item->boundingRect()) : QRectF();
    };
    const auto soon = [&](auto&& holds) {
        return driveUntil(3.0, [&](const DriveState&) { return holds(); });
    };

    scene.setSettings({{"hud.preset", "tinypedal"}});
    if (!soon([&] {
            return shows("tinyCentre") && shows("tinySession") && shows("tinyTiming") && shows("tinyLeds") &&
                   text("tinySpeed").toInt() == hud->speed().toInt() && others.fuel()["some"].toBool() &&
                   others.tyres().size() == 4;
        }))
        return "the TinyPedal layout doesn't show the drive";
    // The pedals' trail goes on
    const double at = others.trailNow();
    if (!soon([&] {
            return others.trailNow() > at && others.trail().last(others.trailNow(), 5000.0).size() > 1;
        }))
        return "the pedals' trail stands still";
    // Its parts go and come: one that starts shown, one that starts hidden
    scene.setSettings({{"hud.tinyPedal.show.rpmLed", false}, {"hud.tinyPedal.show.steeringMeter", true}});
    if (!soon([&] { return !shows("tinyLeds") && shows("tinySteering"); }))
        return "the TinyPedal layout's parts don't follow their settings";
    scene.setSettings({{"hud.tinyPedal.show.rpmLed", true}, {"hud.tinyPedal.show.steeringMeter", false}});
    if (!soon([&] { return shows("tinyLeds") && !shows("tinySteering"); }))
        return "the TinyPedal layout's parts don't come back";

    scene.setSettings({{"hud.preset", "irdashies"}});
    if (!soon([&] {
            return shows("irCentre") && !shows("tinyCentre") && shows("irTimer") && !shows("irStandings") &&
                   text("irSpeed") == hud->speed() && text("irGear") == hud->gear() &&
                   // The notices start under the delta's bar
                   (!shows("irDelta") || place("hudNotices").top() >= place("irDelta").bottom());
        }))
        return "the irDashies layout doesn't show the drive";

    scene.setSettings({{"hud.preset", "racevision"}});
    if (!soon([&] {
            // The minutes of its times have two figures
            return shows("visionPill") && !shows("irCentre") && shows("visionLaps") &&
                   !shows("visionAround") && text("visionGear") == hud->gear() &&
                   text("visionClass") == "Road" && others.best().size() == hud->best().size() + 1 &&
                   text("visionRunning") != "";
        }))
        return "the RaceVision layout doesn't show the drive";

    scene.setSettings({{"hud.preset", "h2h"}});
    if (!soon([&] {
            return shows("h2hCells") && !shows("visionPill") && shows("h2hOwn") && shows("h2hRunning") &&
                   !shows("h2hAhead") && !shows("h2hDelta") && text("h2hSpeed") == hud->speed() &&
                   text("h2hGear") == hud->gear();
        }))
        return "the Head to Head layout doesn't show the drive";

    scene.setSettings({{"hud.preset", "retro"}});
    if (!soon([&] {
            return shows("retroDial") && !shows("h2hCells") && shows("retroTyres") && shows("retroLaps") &&
                   shows("retroMap") && !shows("retroRow") && text("retroSpeed") == hud->speed() &&
                   text("retroGear") == hud->gear() &&
                   (!shows("retroDelta") || place("hudNotices").top() >= place("retroDelta").bottom());
        }))
        return "the Retro layout doesn't show the drive";

    scene.setSettings({{"hud.preset", "blocks"}});
    if (!soon([&] {
            // Its corners go one by one as the window gets narrower
            return shows("blocksCentre") && !shows("retroDial") && shows("blocksSector") &&
                   shows("blocksInputs") == (root->width() >= 1024.0) &&
                   shows("blocksTyres") == (root->width() >= 1536.0) && !shows("blocksRow") &&
                   !shows("blocksPlace") && text("blocksSpeed") == hud->speed() &&
                   text("blocksGear") == hud->gear() && !others.running().isEmpty() &&
                   others.sectors().size() == 3 &&
                   (!shows("blocksDelta") || place("hudNotices").top() >= place("blocksDelta").bottom());
        }))
        return "the Blocks layout doesn't show the drive";

    scene.setSettings({{"hud.preset", "grand-prix"}});
    if (!soon([&] {
            return shows("grandPrixCluster") && !shows("blocksCentre") && shows("grandPrixLap") &&
                   shows("grandPrixWear") && shows("grandPrixMap") && !shows("grandPrixRow") &&
                   text("grandPrixSpeed") == hud->speed() && text("grandPrixGear") == hud->gear() &&
                   !text("grandPrixClock").isEmpty() && others.tyres().size() == 4;
        }))
        return "the Grand Prix layout doesn't show the drive";
    return nullptr;
}

const char* SelfTest::tryLapCard() {
    SceneControls& scene = window_.scene();
    auto* hud = qobject_cast<HudModel*>(scene.hud());
    QQuickItem* root = window_.overlay()->root();
    const auto shows = [&](const char* name) { return visibleItem(root, name) != nullptr; };
    const auto text = [&](const char* name) {
        const QQuickItem* item = visibleItem(root, name);
        return item != nullptr ? item->property("text").toString() : QString();
    };
    const auto here = [](auto&& holds) { return [holds](const DriveState&) { return holds(); }; };
    const auto press = [&](int which) {
        for (const QEvent::Type type : {QEvent::KeyPress, QEvent::KeyRelease}) {
            QKeyEvent event(type, which, Qt::NoModifier);
            QCoreApplication::sendEvent(&window_, &event);
        }
        scene.state();
    };
    const PlayerSettings before = scene.settings();

    // A lap: its line, all of it, and away
    LapSummary lap;
    lap.lap = 1;
    lap.time = 83456.0;
    lap.sectors = {30000.0, 28000.0, 25456.0};
    lap.topSpeed = 200.0;
    lap.corners.push_back({.number = 1, .name = "First", .speed = 80.0, .best = 90.0});
    hud->tellOf(lap);
    if (!shows("lapLine") || shows("lapCard") || text("lapTime") != "1:23.456")
        return "the lap just driven isn't told of";
    hud->setLapOpen(true);
    if (!shows("lapCard") || shows("lapLine") || text("lapCornerName") != "First")
        return "the lap's line doesn't open into its card";
    const QString metric = hud->lap()["figures"].toList().value(0).toMap()["value"].toString();
    scene.setSpeedUnit("mph");
    const QString imperial = hud->lap()["figures"].toList().value(0).toMap()["value"].toString();
    scene.changeSettings(before);
    if (metric != "200" || imperial != "124")
        return "the lap's speeds don't follow the speed's unit";
    press(Qt::Key_Escape);
    if (scene.paused() || shows("lapCard") || !shows("lapLine"))
        return "Esc doesn't fold the lap's card before it pauses";
    scene.setSettings({{"hud.lapSummary", false}});
    if (shows("lapLine") || !hud->lap().isEmpty())
        return "the lap stays though it is switched off";
    scene.changeSettings(before);

    // The suspension's panel
    if (shows("suspensionPlate"))
        return "the suspension shows though nobody asked for it";
    scene.setSettings({{"hud.engineeringTelemetry", true}});
    const bool panel = driveUntil(3.0, here([&] {
                                      return shows("suspensionPlate") && text("suspensionSlip") != "" &&
                                             hud->suspension()["wheels"].toList().size() == 4;
                                  }));
    scene.changeSettings(before);
    if (!panel || !driveUntil(3.0, here([&] { return !shows("suspensionPlate"); })))
        return "the suspension's panel doesn't come and go with its setting";

    // Notices: the view, the HUD hidden, and who drives
    const QString view = scene.seatName();
    scene.setSeatName(view == "hood" ? "nose" : "hood");
    if (!shows("viewNotice") || text("viewName") != (view == "hood" ? "Nose" : "Hood"))
        return "the new view's name doesn't show";
    scene.setSeatName(view);
    press(Qt::Key_H);
    if (scene.hudShown() || !shows("hudHiddenNote"))
        return "the HUD goes without a word";
    press(Qt::Key_H);
    if (!scene.hudShown() || shows("hudHiddenNote"))
        return "the HUD is back, but its notice stays";
    const bool drove = scene.autopilot();
    scene.setAutopilot(true);
    const bool said = driveUntil(3.0, here([&] { return shows("inputOffNotice"); }));
    scene.setAutopilot(false);
    const bool unsaid = driveUntil(3.0, here([&] { return !shows("inputOffNotice"); }));
    scene.setAutopilot(drove);
    scene.changeSettings(before);
    return said && unsaid ? nullptr : "the HUD doesn't say when the autopilot drives";
}

const char* SelfTest::tryCarsAbout() {
    SceneControls& scene = window_.scene();
    auto* hud = qobject_cast<HudModel*>(scene.hud());
    QQuickItem* root = window_.overlay()->root();
    const auto shows = [&](const char* name) { return visibleItem(root, name) != nullptr; };
    const PlayerSettings before = scene.settings();
    // One car stands on the grid while the others drive off
    if (!driveUntil(10.0, [&](const DriveState&) { return !hud->names().isEmpty() && shows("hudName"); }))
        return "the cars about have no names";
    const QVariantMap name = hud->names().value(0).toMap();
    if (!name["place"].toString().startsWith("P") || name["label"].toString().isEmpty())
        return "a name over a car doesn't say whose it is";
    if (!driveUntil(10.0,
                    [&](const DriveState&) { return hud->splits().size() == 1 && shows("hudSplits"); }) ||
        !hud->splits().value(0).toMap()["ahead"].toBool())
        return "the HUD has no gap to the next in the race";
    scene.setSettings({{"hud.showPlayerNames", false}, {"hud.splitGaps", false}});
    const bool gone = driveUntil(3.0, [&](const DriveState&) {
        return hud->names().isEmpty() && !shows("hudSplits") && !shows("hudName");
    });
    scene.changeSettings(before);
    if (!gone)
        return "the names or gaps stay though they are switched off";
    // Nobody comes by: a made-up car, beside
    HudModel::About about;
    about.cars.push_back({.car = 0, .place = {-3.0, 0.0, 0.0}, .turn = {}, .drawn = true});
    hud->setAbout(about, nullptr, RaceDrivers::of(before, 2));
    if (hud->radarOpacity() != 1.0 || !hud->radar().right)
        return "the radar doesn't show a car beside";
    return nullptr;
}

const char* SelfTest::tryRoomPage() {
    SceneControls& scene = window_.scene();
    RoomModel& room = scene.room();
    if (!room.possible())
        return nullptr;
    QQuickItem* root = window_.overlay()->root();
    const PlayerSettings before = scene.settings();
    const auto item = [root](const char* name) { return visibleItem(root, name); };
    const auto text = [&](const char* name) {
        const QQuickItem* there = item(name);
        return there != nullptr ? there->property("text").toString() : QStringLiteral("(not there)");
    };
    const auto push = [&](const char* name) {
        QQuickItem* there = item(name);
        if (there == nullptr || !there->isEnabled())
            return false;
        there->forceActiveFocus();
        pressKey(Qt::Key_Return);
        return true;
    };
    const auto status = [&](const char* what) { return room.status()[what]; };
    test::MadeUpWire* wire = nullptr;
    OnlineSession::setWires([&wire] {
        auto made = std::make_unique<test::MadeUpWire>();
        wire = made.get();
        return made;
    });
    // What was said is heard as a picture is made
    const auto hear = [&] {
        scene.state();
        QCoreApplication::sendPostedEvents();
    };
    const auto end = [&](const char* problem) {
        scene.leaveRoom();
        OnlineSession::setWires({});
        scene.changeSettings(before);
        return problem;
    };

    PlayerSettings unnamed = before;
    unnamed.driverName = "Apex Falcon 100";
    unnamed.driverNameMadeUp = true;
    unnamed.driverNameAsked = false;
    unnamed.hideRoomCode = false;
    scene.changeSettings(unnamed);
    if (!push("railMultiplayer") || item("roomHost") == nullptr)
        return end("Multiplayer on the title screen didn't open the room's page");
    if (item("lobbySettings") != nullptr || item("roomCode") != nullptr)
        return end("the room's page shows a room before there is one");
    if (!push("roomHost") || !room.asksName() || scene.online() != nullptr)
        return end("the first room doesn't ask for the player's name");
    room.giveName(" Ana Lima ");
    if (scene.settings().driverName != "Ana Lima" || !scene.settings().driverNameAsked ||
        scene.online() == nullptr || wire == nullptr || wire->opened.size() != 1)
        return end("the name that was given isn't kept, or no room is opened after it");
    wire->server(R"({"t":"welcome","iceServers":[]})");
    hear();
    if (status("state") != "waiting" || text("roomCode").size() != 6 || item("roomStart") == nullptr ||
        item("lobbySettings") == nullptr || item("roomHost") != nullptr)
        return end("an open room isn't shown with its code and settings");

    // Somebody comes
    const auto come = [&](const std::string& id, const char* name, const char* peer) {
        const std::string link = "room_guest_" + id;
        wire->server(R"({"t":"signal","from":")" + id + R"(","data":{"sdp":{"type":"offer","sdp":"x"}}})");
        hear();
        wire->link(link);
        hear();
        net::Hello hello;
        hello.name = name;
        hello.code = "BOB";
        hello.vehicle = "vw-scirocco-gtx";
        hello.track = scene.trackId().toStdString();
        hello.protocol = net::kProtocol;
        hello.physics = 539;
        hello.knowsTimedRaces = hello.knowsComputerDrivers = true;
        wire->say(net::wire::PeerText{link, net::writeEnvelope({hello, peer, {}})});
        hear();
    };
    come("0123456789ab", "Bob", "peer_bob");
    if (room.players().size() != 2 || room.players()[1].toMap()["name"] != "Bob")
        return end("a player who came isn't in the room");
    if (item("roomKick1") == nullptr || item("roomKick0") != nullptr)
        return end("a player who came isn't on the page");

    // A number and a team for them, and race control's word
    {
        const auto inCard = [root](const char* name) {
            return visibleItem(root->window()->contentItem(), name);
        };
        const auto give = [&](const char* button, const char* number, const char* team) {
            if (!push(button))
                return false;
            QCoreApplication::sendPostedEvents();
            QQuickItem* field = inCard("entryNumber");
            QQuickItem* name = inCard("entryTeam");
            QQuickItem* save = inCard("entrySave");
            if (field == nullptr || name == nullptr || save == nullptr)
                return false;
            field->setProperty("text", number);
            name->setProperty("text", team);
            QMetaObject::invokeMethod(save, "clicked");
            hear();
            return true;
        };
        const auto driver = [&](int i) { return room.players()[i].toMap(); };
        if (!give("roomEntry1", "07", " Blue  Racing ") || driver(1)["number"] != "07" ||
            driver(1)["team"] != "Blue Racing")
            return end("a driver isn't given their number and team");
        if (!give("roomEntry0", "07", "") || driver(0)["number"].toString() == "07" ||
            inCard("entryNumber")->property("error").toString().isEmpty())
            return end("two drivers may have one number, or the card doesn't say why not");
        if (auto* card = root->findChild<QObject*>("roomEntryCard"))
            QMetaObject::invokeMethod(card, "close");
        QCoreApplication::sendPostedEvents();
        if (driver(1)["director"].toBool() || !push("roomDirector1"))
            return end("a guest directs the race unasked, or can't be made its director");
        hear();
        if (!driver(1)["director"].toBool() || item("roomDirector0") != nullptr)
            return end("a guest isn't made the race's director");
        if (item("raceControlCard") != nullptr || item("roomCalls1") != nullptr)
            return end("race control is there without a race");
    }

    // The host's choices, on the page and to the others
    wire->messages.clear();
    room.set("laps", "7");
    room.set("weather", "heavy_rain");
    room.set("timeOfDay", "night");
    hear();
    QQuickItem* laps = item("room-laps");
    if (laps == nullptr || laps->property("value").toInt() != 7 ||
        std::ranges::none_of(wire->messages, [](const auto& said) {
            return said.second.find("\"laps\":7") != std::string::npos;
        }))
        return end("the host's laps aren't on the page, or the others aren't told");
    if (!scene.raining() || scene.settings().weather != before.weather)
        return end("the room's weather isn't over the host's circuit, or became the player's own");
    // The computer's drivers, after everybody else and without what only players have
    if (item("room-computerSkill") != nullptr)
        return end("the computer's drivers have a level while there are none");
    room.set("computers", "2");
    hear();
    if (room.players().size() != 4 || !room.players()[3].toMap()["computer"].toBool() ||
        room.players()[3].toMap()["name"].toString().isEmpty() ||
        room.players()[3].toMap()["car"] != room.players()[0].toMap()["car"] ||
        room.players()[1].toMap()["computer"].toBool() || item("roomKick2") != nullptr)
        return end("the computer's drivers aren't in the room as such");
    QQuickItem* level = item("room-computerSkill");
    if (level == nullptr || level->property("value").toInt() != 100)
        return end("the computer's drivers have no level, or not the usual one");
    level->forceActiveFocus();
    pressKey(Qt::Key_Left);
    hear();
    if (scene.online()->room().settings().computerSkill != 99)
        return end("Left on the computer drivers' level doesn't lower it");
    room.set("computers", "0");
    hear();
    if (room.players().size() != 2 || item("room-computerSkill") != nullptr)
        return end("the computer's drivers stay in the room without any");
    room.set("carClass", "f1");
    hear();
    if (room.warnings()["car"].toString().isEmpty() || item("roomCarWarning") == nullptr)
        return end("a car of another class isn't told that it is one");
    // Greyed out with its reason, it can still be reached
    if (item("roomStart")->property("reason").toString().isEmpty() || !push("roomStart") ||
        scene.online()->room().starting())
        return end("a car of another class may start the room's race");
    room.set("carClass", "any");
    hear();
    if (!item("roomStart")->property("reason").toString().isEmpty())
        return end("the race can't be started with a car that is let in");
    scene.setSettings({{"desktop.hideRoomCode", true}});
    hear();
    if (text("roomCode").contains(QRegularExpression("[A-Z0-9]")))
        return end("streamer mode shows the room's code");
    scene.setSettings({{"desktop.hideRoomCode", false}});
    // While the countdown runs nothing changes any more
    if (!push("roomStart") || !scene.online()->room().starting())
        return end("Start race doesn't start the countdown");
    room.set("laps", "9");
    hear();
    if (scene.online()->room().settings().laps != 7)
        return end("the race's laps change while it begins");
    room.callOff();
    hear();
    // Out with somebody, once it was asked
    if (!push("roomKick1") || room.players().size() != 2)
        return end("Kick doesn't ask first");
    if (auto* card = root->findChild<QObject*>("roomKickCard"))
        QMetaObject::invokeMethod(card, "finish", Q_ARG(QVariant, QVariant("confirmed")));
    hear();
    if (room.players().size() != 1)
        return end("a player who was kicked is still there");
    come("0123456789ac", "Cara", "peer_cara");
    if (room.players().size() != 2)
        return end("nobody can come after somebody was kicked");
    // Leaving somebody asks first
    if (!push("roomLeave") || scene.online() == nullptr)
        return end("closing a room with somebody in it doesn't ask");
    if (auto* card = root->findChild<QObject*>("roomLeaveCard"))
        QMetaObject::invokeMethod(card, "finish", Q_ARG(QVariant, QVariant("confirmed")));
    hear();
    if (scene.online() != nullptr || status("state") != "idle" || item("roomHost") == nullptr)
        return end("the room isn't closed after its question");
    if (scene.raining())
        return end("the room's rain stays after it");

    // Into somebody else's, on a circuit that isn't here
    QQuickItem* code = item("roomJoinCode");
    if (code == nullptr)
        return end("there is nowhere to type a room's code");
    code->setProperty("text", "abc");
    if (!push("roomJoin") || wire->opened.size() != 1 || code->property("text") != "ABC")
        return end("Join doesn't go into the room of that code");
    wire->server(R"({"t":"password","wrong":false})");
    hear();
    if (item("roomJoinPassword") == nullptr || code->property("error").toString().isEmpty())
        return end("a room's password isn't asked for");
    item("roomJoinPassword")->setProperty("text", "pw");
    if (!push("roomJoin"))
        return end("a room can't be joined again with its password");
    wire->server(R"({"t":"welcome","iceServers":[]})");
    hear();
    wire->server(R"({"t":"signal","data":{"sdp":{"type":"answer","sdp":"x"}}})");
    wire->link("room_host");
    hear();
    net::Lobby lobby;
    lobby.host = "peer_carl";
    lobby.protocol = net::kProtocol;
    lobby.physics = 539;
    lobby.settings.track = "a-circuit-from-later";
    lobby.settings.laps = 12;
    lobby.players.resize(2);
    lobby.players[0].peer = "peer_carl";
    lobby.players[0].name = "Carl";
    lobby.players[1].peer = scene.online()->room().peer();
    lobby.players[1].name = "Ana Lima";
    wire->say(net::wire::PeerText{"room_host", net::writeEnvelope({lobby, "peer_carl", {}})});
    hear();
    if (room.players().size() != 2 || item("roomReady") == nullptr || item("roomStart") != nullptr ||
        item("room-laps") != nullptr)
        return end("a guest doesn't see the host's room as such");
    if (room.choices()["laps"] != "12" || item("roomReady")->isEnabled() ||
        item("roomCircuitWarning") == nullptr || item("roomSwitchCircuit") != nullptr)
        return end("a guest without the room's circuit isn't told, or may be ready");
    lobby.settings.track = scene.trackId().toStdString();
    wire->say(net::wire::PeerText{"room_host", net::writeEnvelope({lobby, "peer_carl", {}})});
    hear();
    if (item("roomCircuitWarning") != nullptr || !push("roomReady") ||
        std::ranges::none_of(wire->messages,
                             [](const auto& said) { return said.second.find("ready") != std::string::npos; }))
        return end("a guest can't say that they are ready");
    // Put out by the host: told why, until it is read
    wire->say(net::wire::PeerText{
        "room_host", net::writeEnvelope({net::Refused{net::Refused::Why::Kicked, {}, {}}, "peer_carl", {}})});
    hear();
    if (scene.online() != nullptr || room.left()["title"].toString().isEmpty() ||
        item("roomJoinCode") == nullptr)
        return end("a guest who was put out isn't told so");
    room.dismissLeft();
    if (auto* card = root->findChild<QObject*>("roomLeftCard"))
        QMetaObject::invokeMethod(card, "close");
    QCoreApplication::sendPostedEvents();
    if (!room.left().isEmpty())
        return end("what was read is told again");
    pressKey(Qt::Key_Escape);
    if (item("railMultiplayer") == nullptr)
        return end("Esc didn't close the room's page");
    return end(nullptr);
}

const char* SelfTest::tryRaceControl() {
    SceneControls& scene = window_.scene();
    RoomModel& room = scene.room();
    QQuickItem* root = window_.overlay()->root();
    auto* race = qobject_cast<RaceModel*>(scene.race());
    const auto item = [root](const char* name) { return visibleItem(root->window()->contentItem(), name); };
    const auto click = [&](const char* name) {
        QQuickItem* there = item(name);
        if (there == nullptr || !there->isEnabled())
            return false;
        QMetaObject::invokeMethod(there, "clicked");
        scene.state();
        QCoreApplication::sendPostedEvents();
        return true;
    };
    const auto confirm = [root](const char* name) {
        if (auto* card = root->findChild<QObject*>(name))
            QMetaObject::invokeMethod(card, "finish", Q_ARG(QVariant, QVariant("confirmed")));
    };
    const auto driver = [&room] { return room.players()[0].toMap(); };
    // The HUD hears it from the drive, a few steps later
    const auto comes = [&](const auto& there) {
        for (int i = 0; i < 200 && !there(); i++) {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
            scene.state();
        }
        return there();
    };
    const auto back = [&](const char* problem) {
        scene.setPaused(false);
        return problem;
    };

    scene.setPaused(true);
    scene.setMenuChoice(static_cast<int>(scene.menuItems().indexOf("Multiplayer")));
    pressKey(Qt::Key_Return);
    QCoreApplication::sendPostedEvents();
    if (item("raceControlCard") == nullptr || item("roomCalls0") == nullptr)
        return back("the host of a room's race has no race control on its page");
    if (item("controlGreen")->isEnabled() || !click("controlFcy") || room.control()["kind"] != "fcy" ||
        !item("controlGreen")->isEnabled())
        return back("the race's yellow doesn't come out at race control's word");
    if (race == nullptr || !comes([race] { return !race->director().isEmpty(); }))
        return back("the race's yellow isn't on the HUD");
    if (!click("controlGreen") || !room.control()["ending"].toBool())
        return back("the race's yellow doesn't end");

    if (!click("roomCalls0") || item("directorPlus5") == nullptr)
        return back("a driver's calls don't open");
    if (!click("directorPlus5") || !click("directorDriveThrough") || driver()["calls"].toList().size() != 2 ||
        driver()["penalty"].toInt() != 5 || driver()["owes"].toString().isEmpty())
        return back("the director's penalties aren't the driver's");
    if (!comes([race] { return !race->toServe().isEmpty(); }))
        return back("the penalty to be served isn't on the HUD");
    if (!click("directorRescindAll") || driver()["penalty"].toInt() != 0 ||
        !driver()["owes"].toString().isEmpty() || !comes([race] { return race->toServe().isEmpty(); }))
        return back("penalties that were taken back stay");
    if (auto* card = root->findChild<QObject*>("directorCard"))
        QMetaObject::invokeMethod(card, "close");
    QCoreApplication::sendPostedEvents();
    // Asked first
    if (!click("controlRed") || room.control()["kind"] == "red")
        return back("the race is stopped without a question");
    confirm("controlQuestion");
    scene.state();
    if (room.control()["kind"] != "red")
        return back("the race isn't stopped after its question");
    pressKey(Qt::Key_Escape);
    return back(nullptr);
}

const char* SelfTest::tryWatching() {
    SceneControls& scene = window_.scene();
    QQuickItem* root = window_.overlay()->root();
    auto* watch = qobject_cast<WatchModel*>(scene.watchObject());
    const auto item = [root](const char* name) { return visibleItem(root->window()->contentItem(), name); };
    const auto words = [&item](const char* name) {
        const QQuickItem* there = item(name);
        return there != nullptr ? there->property("text").toString() : QString();
    };
    const auto next = [&] {
        onlineStep_++;
        onlineFrames_ = 0;
        return nullptr;
    };
    if (onlineStep_ == 11) {
        // A car of one's own again
        if (onlineFrames_ == 1)
            scene.leaveRoom();
        if (scene.watching() || scene.online() != nullptr)
            return "the room is watched after it was left";
        if (item("watchHud") != nullptr || !scene.live() || scene.paused())
            return "the drive doesn't go on after the room";
        return onlineFrames_ < 10 ? nullptr : next();
    }
    if (onlineStep_ == 9 && onlineFrames_ == 1) {
        scene.setLive(false);
        scene.setLive(true);
        auto session = std::make_unique<OnlineSession>();
        scene.enterRoom(std::move(session));
        scene.online()->offerByHand();
        scene.room().setWatching(true);
    }
    // Two that drive round, 14 m and 60 m along from the line
    const Track& track = scene.track();
    std::vector<net::RemoteCar> cars(2);
    for (std::size_t i = 0; i < 2; i++) {
        const TrackSample at = track.sampleAt(i == 0 ? 60.0 : 14.0);
        net::RemoteCar& car = cars[i];
        car.peer = i == 0 ? "one" : "two";
        car.info.code = i == 0 ? "ONE" : "TWO";
        car.info.name = i == 0 ? "First Driver" : "Second Driver";
        car.info.colour = "#12AB34";
        car.info.livery = net::liveryWord({net::signOf(kDefaultCarId), 0});
        car.position = {at.position.x, at.position.y + 0.5, at.position.z};
        const double half = 0.5 * std::atan2(at.tangent.x, at.tangent.z);
        car.turn = {0.0, std::sin(half), 0.0, std::cos(half)};
        car.along = i == 0 ? 60.0 : 14.0;
        car.info.race.emplace().race = "practice";
        car.info.race->distance = car.along;
        car.speedKmh = 72.0;
        car.throttle = 1.0;
        car.solid = true;
    }
    scene.online()->pretend(cars);
    const SceneState seen = scene.state();
    const Vector3 eye{seen.camera.position[0], seen.camera.position[1], seen.camera.position[2]};
    if (onlineStep_ == 9) {
        if (!scene.watching() || seen.others.size() != 2)
            return "a room can't be watched";
        if (watch->car()["peer"] != "one" || !watch->chooses())
            return "the camera doesn't follow the leader by itself";
        // (Its matrix's last column is its place)
        if (seen.car.empty() || distance({seen.car[0][12], seen.car[0][13], seen.car[0][14]},
                                         scene.liveState()->pose.position) < 50.0)
            return "the car of somebody who watches is seen";
        if (distance(eye, cars[0].position) > 30.0)
            return "the camera isn't by the car that is watched";
        if (words("watchName") != "First Driver" || words("watchSpeed") != "72" ||
            words("watchState") != "Watching the room")
            return "who is watched isn't on the screen";
        if (const auto* hud = root->findChild<QQuickItem*>("hud"); hud != nullptr && hud->isVisible())
            return "the HUD of one's own car lies over the others'";
        if (scene.menuItems().contains("Garage"))
            return "the menu has a garage for no car";
        pressKey(Qt::Key_Right);
        return next();
    }
    if (watch->car()["peer"] != "two" || watch->chooses() || distance(eye, cars[1].position) > 30.0)
        return "the next car isn't watched at its key";
    if (words("watchName") != "Second Driver")
        return "the next car's driver isn't on the screen";
    if (onlineFrames_ < 20)
        return "";
    pressKey(Qt::Key_Space);
    if (!scene.online()->focus().isAuto())
        return "the camera doesn't choose again at its key";
    scene.setPaused(true);
    if (item("watchHud") != nullptr)
        return "the pause menu lies under the watcher's screen";
    scene.setPaused(false);
    return next();
}

const char* SelfTest::tryOnline(bool& done) {
    SceneControls& scene = window_.scene();
    const auto live = scene.liveState();
    if (!live)
        return "nobody drives as the other players come";
    const auto next = [&] {
        onlineStep_++;
        onlineFrames_ = 0;
        return nullptr;
    };
    constexpr int kLoads = 1500;
    const auto late = [&](const char* problem) { return onlineFrames_ > kLoads ? problem : nullptr; };
    onlineFrames_++;
    if (onlineStep_ == 0) {
        // Out of the box, where everybody is let through, and driven: so they are by a car nobody drives
        scene.setLive(false);
        scene.setLive(true);
        scene.setAutopilot(true);
        scene.enterRoom(std::make_unique<OnlineSession>());
        if (!scene.live() || !scene.autopilot())
            return "the drive ended on the way into a room, or lost its autopilot";
        return next();
    }
    if (onlineStep_ >= 9 && onlineStep_ < 12) {
        const char* const problem = tryWatching();
        return problem != nullptr && onlineFrames_ > 300 ? problem : nullptr;
    }
    if (onlineStep_ == 12) {
        scene.setAutopilot(false);
        done = true;
        return nullptr;
    }
    // One drives the other listed car and is raced against, the other a car that isn't here and is let
    // through
    const auto beside = [&](double ahead, double right) {
        const Vector3 off = rotated({-right, 0.0, ahead}, live->pose.orientation);
        return Vector3{live->pose.position.x + off.x, live->pose.position.y, live->pose.position.z + off.z};
    };
    std::vector<net::RemoteCar> cars(2);
    cars[0].peer = "one";
    cars[0].info.code = "ONE";
    cars[0].info.colour = "#12AB34";
    cars[0].info.livery = net::liveryWord({net::signOf(kDefaultCarId), 0});
    cars[0].position = onlineStep_ == 2 ? beside(3.0, 0.3) : beside(14.0, 0.0);
    cars[1].peer = "two";
    cars[1].info.code = "TWO";
    cars[1].info.vehicle = "a-car-from-later";
    cars[1].position = beside(12.0, -4.0);
    cars[1].hazard = true;
    for (net::RemoteCar& car : cars) {
        car.turn = live->pose.orientation;
        car.along = live->place.s;
        car.velocity = live->pose.velocity;
        car.speedKmh = live->place.forwards * 3.6;
        car.solid = true;
    }
    if (onlineStep_ < 4)
        scene.online()->pretend(cars);
    const SceneState seen = scene.state();
    const auto ghosts =
        std::ranges::count_if(seen.others, [](const FieldCar& car) { return car.ghost.has_value(); });
    auto* hud = qobject_cast<HudModel*>(scene.hud());
    switch (onlineStep_) {
    case 1: {
        if (seen.others.size() != 2)
            return late("the other players' cars aren't drawn");
        if (ghosts != 1 || seen.others[1].ghost.value_or(1.0F) > 0.31F)
            return late("a car that is let through isn't drawn see-through, or another is");
        if (seen.others[0].kind == seen.others[1].kind)
            return "another player's mod car isn't drawn as itself";
        if (std::ranges::none_of(hud->names(), [](const QVariant& name) {
                return name.toMap()["label"].toString().contains("ONE");
            }))
            return late("another player's name isn't over their car");
        if (live->touched.times != 0)
            return "another player's car was touched from afar";
        return next();
    }
    case 2:
        if (live->touched.times == 0)
            return late("another player's car isn't felt");
        if (live->touched.car != 1)
            return "a car that is let through was felt";
        return onlineFrames_ < 30 ? nullptr : next();
    case 3:
        // They are in the replay too, where nobody sends anything
        if (!scene.openReplay(false, false))
            return late("there is no replay of a drive in a room");
        // It opens some seconds back, before they came
        scene.replay()->seek(1e9);
        if (scene.state().others.empty())
            return "the other players aren't in the replay";
        // Left open: leaving the room closes it
        return next();
    case 4:
        if (onlineFrames_ == 1)
            scene.leaveRoom();
        if (scene.replaying())
            return "a replay stays open after its room is left";
        if (scene.online() != nullptr || !scene.state().others.empty())
            return "the other players stay after the room is left";
        if (!scene.live())
            return "leaving the room ended the drive";
        return onlineFrames_ < 10 ? nullptr : next();
    case 5: {
        // A race in a room of one's own, on the way to its lights
        if (onlineFrames_ == 1) {
            scene.setLive(false);
            scene.setLive(true);
            scene.setAutopilot(true);
            scene.enterRoom(std::make_unique<OnlineSession>());
            scene.online()->offerByHand();
            scene.raceInRoom(1, 2, false, 0);
        }
        if (!scene.racing() || live->race == nullptr)
            return late("a room's race doesn't begin");
        if (!scene.autopilot() || !live->race->online || live->race->phase != RaceState::Phase::Lights ||
            !live->ownRace || live->ownRace->started || live->race->order.size() != 1 ||
            live->race->order[0].car != OnlineSession::kNumbers - 1)
            return "a room's race begins otherwise than on its grid";
        if (std::abs(live->place.forwards) > 0.1)
            return "the car doesn't wait for a room's lights";
        const QStringList menu = scene.menuItems();
        if (!menu.contains("Leave race") || !menu.contains("Restart race") ||
            menu.contains("Race settings") || !scene.canRestart())
            return "the menu isn't that of a room's race";
        if (scene.raceDrivers().codes.size() != OnlineSession::kNumbers ||
            scene.raceDrivers().codes.back().empty())
            return "a room's race doesn't know this player";
        return onlineFrames_ < 20 ? nullptr : next();
    }
    case 6:
        // Asked for anew, it is another one: a rolling one, which comes sooner; then out of it
        if (onlineFrames_ == 1) {
            onlineRun_ = live->ownRace ? live->ownRace->run : 0;
            net::RoomSettings rolling = scene.online()->room().settings();
            rolling.start = net::StartKind::Rolling;
            scene.online()->room().settle(rolling, true);
            scene.restartRace();
        }
        if (onlineFrames_ < 20 || !live->ownRace || live->ownRace->run == onlineRun_)
            return late("a room's race can't be started again");
        return next();
    case 7: {
        // Race control, once it is on its way
        if (!live->ownRace || !live->ownRace->started)
            return late("a room's race doesn't start");
        if (const char* problem = tryRaceControl())
            return problem;
        scene.leaveRoomRace();
        return next();
    }
    case 8:
        if (scene.racing() || live->ownRace || live->race)
            return late("a room's race goes on without this player");
        if (scene.online() == nullptr || !scene.live() || scene.menuItems().contains("Leave race"))
            return "leaving a room's race left the room, or ended the drive";
        scene.leaveRoom();
        return next();
    default:
        return nullptr;
    }
}

const char* SelfTest::tryDamage() {
    SceneControls& scene = window_.scene();
    const auto* hud = qobject_cast<HudModel*>(scene.hud());
    const PlayerSettings before = scene.settings();
    QQuickItem* root = window_.overlay()->root();
    root->setProperty("dev", false);
    const auto* panel = root->findChild<QQuickItem*>("damagePanel");
    const auto* alert = root->findChild<QQuickItem*>("damageAlert");
    if (panel == nullptr || alert == nullptr)
        return "the HUD has no place for damage";
    const auto broken = [](const DriveState& car) { return car.damage.has_value(); };
    const auto whole = [](const DriveState& car) { return !car.damage && !car.wrecked; };
    scene.setSettings({{"practiceDamage", "full"}});
    scene.restart();
    if (!driveUntil(3.0, whole) || panel->isVisible() || alert->isVisible())
        return "a new run begins with a broken car, or the HUD says so";
    if (const char* problem = tryBlade())
        return problem;
    if (const char* problem = tryInputs())
        return problem;
    if (const char* problem = tryKeptLaps(false))
        return problem;
    if (const char* problem = tryLayouts())
        return problem;
    if (const char* problem = tryLapCard())
        return problem;
    scene.hitCar("front", 14.0);
    if (!driveUntil(3.0, broken))
        return "a hit broke nothing";
    const QVariantMap damage = hud->damage();
    if (!panel->isVisible() || damage.value("front").toDouble() < 0.4 || damage.value("rear").toDouble() != 0.0 ||
        damage.value("worst") != "Front aero" || !damage.value("overall").toString().endsWith("%"))
        return "the HUD doesn't show what is broken";
    if (!alert->isVisible() || hud->damageAlert().value("title") != "Front aero damage" ||
        !hud->damageAlert().value("critical").toBool())
        return "the HUD doesn't say what has just broken";
    // A new run has a new car, and so has one that nothing breaks
    scene.restart();
    if (!driveUntil(3.0, whole) || panel->isVisible() || alert->isVisible())
        return "a new run didn't repair the car, or the HUD still shows the damage";
    scene.hitCar("left", 9.0);
    if (!driveUntil(3.0, broken) || hud->damage().value("left").toDouble() < 0.4)
        return "a hit on the left broke nothing there";
    scene.setSettings({{"practiceDamage", "off"}});
    if (!driveUntil(3.0, whole))
        return "switching damage off didn't repair the car";
    // Once it can't go on, the next lap begins at speed in a car that is as new
    scene.setSettings({{"practiceDamage", "full"}});
    scene.hitCar("rear", 60.0);
    if (!driveUntil(3.0, [](const DriveState& car) { return car.damage && car.damage->out; }) ||
        hud->damage().value("overall") != "Out" || hud->damageAlert().value("title") != "Terminal damage")
        return "a wreck isn't out, or the HUD doesn't say so";
    if (!driveUntil(5.0, [&](const DriveState& car) { return whole(car) && car.place.forwards > 5.0; }))
        return "a wreck didn't begin its next lap at speed";
    scene.restart();
    scene.changeSettings(before);
    root->setProperty("dev", true);
    driveUntil(1.0, whole);
    return nullptr;
}

const char* SelfTest::tryPits() {
    SceneControls& scene = window_.scene();
    auto* mfd = qobject_cast<MfdModel*>(scene.mfd());
    auto* hud = qobject_cast<HudModel*>(scene.hud());
    const PlayerSettings before = scene.settings();
    QQuickItem* root = window_.overlay()->root();
    window_.overlay()->root()->setProperty("dev", false);
    const auto key = [&](QEvent::Type type, int which) {
        QKeyEvent event(type, which, Qt::NoModifier);
        QCoreApplication::sendEvent(&window_, &event);
        scene.state();
    };
    const auto press = [&](int which) {
        key(QEvent::KeyPress, which);
        key(QEvent::KeyRelease, which);
    };
    const auto comes = [&](double seconds, const auto& so) { return driveUntil(seconds, so); };
    const auto phase = [&](PitPhase wanted) {
        return [wanted](const DriveState& car) { return car.pit && car.pit->phase == wanted; };
    };
    const auto settled = [&] {
        for (int i = 0; i < 4; i++)
            window_.overlay()->polish();
    };
    scene.restart();
    if (!comes(3.0, [](const DriveState& car) { return car.pit && !car.pit->limiter; }) || !mfd->hasPit())
        return "a circuit with a pit lane has no pit stops";
    scene.state();
    if (scene.pitPaint() != 0)
        return "the pit box is painted though nobody was called in";
    press(Qt::Key_Backslash);
    if (!comes(2.0, [](const DriveState& car) { return car.pit->limiter; }) ||
        !hud->pit().value("badge").toString().startsWith("Limiter"))
        return "the pit limiter's key didn't switch it on, or the HUD doesn't say so";
    press(Qt::Key_Backslash);
    if (!comes(2.0, [](const DriveState& car) { return !car.pit->limiter; }))
        return "the pit limiter's key didn't switch it off";
    // The Pit tab: called in, and on the next tyres
    mfd->showTab("pit");
    settled();
    if (mfd->tab() != "pit" || shownItem(root, "mfdPit-1") == nullptr || scene.settings().mfdTab != "pit")
        return "the in-car menu has no Pit tab";
    const QString tyres = mfd->pit().value("compound").toString();
    press(Qt::Key_Down);
    press(Qt::Key_Right);
    press(Qt::Key_Down);
    press(Qt::Key_Right);
    const auto shown = [&](PitPhase of) {
        if (!comes(3.0, phase(of)))
            return false;
        settled();
        const QQuickItem* pill = shownItem(root, "pitPill");
        return pill != nullptr && pill->isVisible();
    };
    if (!comes(2.0, [](const DriveState& car) { return car.pit->orders.boxing; }) ||
        !mfd->pit().value("boxing").toBool() || mfd->pit().value("compound").toString() == tyres)
        return "the Pit tab's keys didn't call the car in or choose its next tyres";
    settled();
    for (const std::string_view each : kCompoundSlotNames) {
        const QString name = QString::fromUtf8(each.data(), static_cast<qsizetype>(each.size()));
        const QQuickItem* tyre = shownItem(root, "mfdPitTyre-" + name);
        if (tyre == nullptr || (tyre->opacity() == 1.0) != (mfd->pit().value("compound").toString() == name))
            return "the Pit tab doesn't mark the next tyres, and only them";
    }
    if (scene.state().pitMarks.size() < scene.pitPaint() || scene.pitPaint() < 40)
        return "the pit box or the way into it isn't painted";
    scene.setSettings({{"pitGuide", false}});
    scene.state();
    const std::size_t box = scene.pitPaint();
    scene.setSettings({{"pitGuide", true}});
    scene.state();
    if (box == 0 || scene.pitPaint() <= box)
        return "the pit guide's setting doesn't hide the way, or hides the box";
    // Down in the box, it is worked on, repaired and sent out on them
    scene.hitCar("front", 8.0);
    if (!comes(2.0, [](const DriveState& car) { return car.damage.has_value(); }))
        return "a hit before a stop broke nothing";
    scene.startInPits(0.0);
    if (!shown(PitPhase::Servicing) || hud->pit().value("badge") != "Crew")
        return "the crew didn't work on a car in its box, or the HUD doesn't show it";
    if (!scene.liveState()->damage || !mfd->pit().value("repairs").toBool())
        return "the crew has nothing to repair on a broken car";
    if (!comes(12.0, phase(PitPhase::Released)))
        return "the crew didn't let the car go";
    const auto after = scene.liveState();
    if (after->damage)
        return "the crew didn't repair the car";
    const auto* garage = qobject_cast<GarageModel*>(scene.garage());
    if (after->pit->stops != 1 || after->pit->orders.boxing || after->compound != after->pit->orders.compound ||
        garage == nullptr || garage->compoundName() != mfd->pit().value("compound").toString())
        return "the tyres chosen for the stop aren't on the car, or not in the Garage";
    scene.restart();
    scene.changeSettings(before);
    window_.overlay()->root()->setProperty("dev", true);
    scene.startInPits(20.0);
    comes(1.0, phase(PitPhase::Lane));
    return nullptr;
}

const char* SelfTest::tryMirrors() {
    SceneControls& scene = window_.scene();
    const QString seat = scene.seatName();
    scene.setPicture({.width = 1280.0, .height = 720.0, .pixelRatio = 2.0});
    scene.setSeatName("cockpit");
    scene.setSettings({{"graphics.carMirrors", true}, {"hud.virtualMirror", "always"}});
    const SceneMirrors on = scene.state().mirrors;
    if (!on.strip || scene.mirrorPlace() != QRectF(474, 12, 333, 83) || on.strip->place.x != 948.0F ||
        on.strip->place.width != 666.0F || on.strip->place.unit != 2.0F)
        return "the HUD's mirror isn't at the top of the screen";
    scene.setSettings({{"graphics.carMirrors", false}, {"hud.virtualMirror", "auto"}});
    const SceneState off = scene.state();
    if (off.mirrors.strip || !scene.mirrorPlace().isEmpty())
        return "the HUD's mirror is there without a race";
    if (off.mirrors.body || (on.body && off.carMaterials.empty()))
        return "the car's mirrors aren't dark when they are off";
    scene.setSettings({{"graphics.carMirrors", true}, {"hud.virtualMirror", "always"}});
    scene.setSeatName("helicopter");
    if (scene.state().mirrors.strip)
        return "the view from the helicopter has a mirror";
    // What the quality has anyway is no choice, and follows it
    scene.setSettings({{"graphics.quality", "low"}});
    const auto isOn = [&](const QVariantMap& of) { return of.value("graphics.carMirrors").toBool(); };
    if (isOn(scene.settingDefaults()) || isOn(scene.settingValues()))
        return "the car's mirrors don't follow the quality";
    scene.setSettings({{"graphics.carMirrors", true}});
    if (!isOn(scene.settingValues()))
        return "the car's mirrors can't be chosen on Low";
    scene.setSettings({{"graphics.carMirrors", false}, {"hud.virtualMirror", "auto"}});
    scene.setSettings({{"graphics.quality", "high"}});
    if (!isOn(scene.settingValues()))
        return "the car's mirrors don't follow the quality back";
    scene.setSeatName(seat);
    return nullptr;
}

void SelfTest::finish(const char* problem) {
    window_.onFrame = nullptr;
    deadline_.stop();
    // A window manager may refuse some sizes, so not all of them are asked for
    if (problem == nullptr && sizes_.size() < 10)
        problem = "the window hardly changed size";
    if (problem == nullptr)
        problem = inputProblem_;
    else if (inputProblem_ != nullptr)
        // Most likely what led to it
        std::fprintf(stderr, "before that: %s\n", inputProblem_);
    if (problem == nullptr && validationMessages_ > 0)
        problem = "Vulkan's validation complained";
    if (problem == nullptr && timings_.measured() == 0)
        problem = "the graphics card gave no timings";
    if (problem == nullptr && window_.sound().gaps() > 0)
        problem = "the sound had gaps";
    const SceneControls& scene = window_.scene();
    if (problem == nullptr && !scene.usage().contains("frames/s"))
        problem = "the computer's use wasn't measured";
    std::printf("%s\n", qPrintable(scene.usage()));
    if (problem == nullptr && scene.hasCarSound() && !scene.carSoundPlayed())
        problem = "the car made no sound";
    if (problem == nullptr && scene.carSoundGaps() > 0)
        problem = "the car's sound had gaps";
    if (const auto kept = driveStats_ ? driveStats_ : window_.scene().driveStats()) {
        std::printf("simulation: %llu steps, %.1f us each, %llu missed, %.2f ms late at most\n",
                    static_cast<unsigned long long>(kept->steps), kept->stepMs * 1000.0,
                    static_cast<unsigned long long>(kept->missed), kept->longestDelayMs);
        if (problem == nullptr && kept->missed > 0)
            problem = "the simulation missed steps";
    }
    if (contentFrom_ >= 0 && !contentDone_)
        std::printf("content: stopped at stage %d, %d frames in, loading %s\n", contentStage_, frames_ - contentFrom_,
                    window_.scene().loading() ? "still" : "over");
    const std::string card = window_.renderer() != nullptr ? window_.renderer()->device().name() : "no card";
    std::printf("%s on %s, %s: %d frames, %zu sizes, %d validation messages%s%s\n",
                problem == nullptr ? "PASS" : "FAIL", qPrintable(QGuiApplication::platformName()),
                card.c_str(), frames_, sizes_.size(), validationMessages_, problem == nullptr ? "" : ": ",
                problem == nullptr ? "" : problem);
    timings_.print();
    if (window_.overlay() != nullptr)
        std::printf("interface drawn %d times, %.2f ms at most\n", window_.overlay()->timesDrawn(),
                    window_.overlay()->worstMs());
    if (window_.sound().playing())
        std::printf("%d gaps in the sound\n", window_.sound().gaps());
    if (scene.carSoundPlayed())
        std::printf("car sound: %d gaps\n", scene.carSoundGaps());
    std::fflush(stdout);
    QGuiApplication::exit(problem == nullptr ? 0 : 1);
}

} // namespace lcd
