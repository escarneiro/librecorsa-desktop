#include "app/qml_overlay.hpp"

#include "app/circuit_stage_item.hpp"
#include "app/focus_nav.hpp"
#include "app/force_test.hpp"
#include "app/glass_area.hpp"
#include "app/input_status.hpp"
#include "app/input_trace_item.hpp"
#include "app/pedal_trail_item.hpp"
#include "app/radar_item.hpp"
#include "app/replay_trace_item.hpp"
#include "app/scene_controls.hpp"
#include "app/sound_test.hpp"
#include "app/telemetry_item.hpp"
#include "app/ui_cues.hpp"

#include <QCoreApplication>
#include <QQmlComponent>
#include <QQuickGraphicsDevice>
#include <QQuickRenderTarget>

#include <algorithm>
#include <chrono>
#include <stdexcept>

namespace lcd {

QmlOverlay::QmlOverlay(QWindow& window, const Renderer& renderer, const QUrl& page,
                       const QVariantMap& properties, SceneControls& scene, InputStatus& input,
                       SoundTest& sound, ForceTest& force)
    : window_(window), renderer_(renderer), engine_(std::make_unique<QQmlEngine>()),
      control_(std::make_unique<Control>(window)), quick_(std::make_unique<QQuickWindow>(control_.get())) {
    static const bool registered = [] {
        qmlRegisterType<GlassArea>("LibreCorsa.Native", 1, 0, "GlassArea");
        qmlRegisterType<InputTraceItem>("LibreCorsa.Native", 1, 0, "InputTraceItem");
        qmlRegisterType<TelemetryItem>("LibreCorsa.Native", 1, 0, "TelemetryItem");
        qmlRegisterType<PedalTrailItem>("LibreCorsa.Native", 1, 0, "PedalTrailItem");
        qmlRegisterType<ReplayTraceItem>("LibreCorsa.Native", 1, 0, "ReplayTraceItem");
        qmlRegisterType<CircuitStageItem>("LibreCorsa.Native", 1, 0, "CircuitStageItem");
        qmlRegisterType<RadarItem>("LibreCorsa.Native", 1, 0, "RadarItem");
        qmlRegisterType<FocusNav>("LibreCorsa.Native", 1, 0, "FocusNav");
        qmlRegisterUncreatableType<Nav>("LibreCorsa.Native", 1, 0, "Nav", "Nav only marks parts: Nav.zone and so on");
        QJSEngine::setObjectOwnership(&Navigation::instance(), QJSEngine::CppOwnership);
        qmlRegisterSingletonInstance("LibreCorsa.Native", 1, 0, "Navigation", &Navigation::instance());
        QJSEngine::setObjectOwnership(&UiCues::instance(), QJSEngine::CppOwnership);
        qmlRegisterSingletonInstance("LibreCorsa.Native", 1, 0, "UiSounds", &UiCues::instance());
        return true;
    }();
    static_cast<void>(registered);
    QQmlComponent component(engine_.get(), page);
    QVariantMap initial = properties;
    initial.insert({{"scene", QVariant::fromValue(&scene)},
                    {"input", QVariant::fromValue(&input)},
                    {"sound", QVariant::fromValue(&sound)},
                    {"force", QVariant::fromValue(&force)}});
    std::unique_ptr<QObject> made(component.createWithInitialProperties(initial));
    root_.reset(qobject_cast<QQuickItem*>(made.get()));
    if (!root_)
        throw std::runtime_error(page.fileName().toStdString() + ": " +
                                 component.errorString().toStdString());
    static_cast<void>(made.release());
    root_->setParentItem(quick_->contentItem());
    Navigation::instance().attach(*quick_);

    quick_->setColor(Qt::transparent);
    quick_->setVulkanInstance(window.vulkanInstance());
    const Device& device = renderer.device();
    quick_->setGraphicsDevice(QQuickGraphicsDevice::fromDeviceObjects(
        device.physical(), device.handle(), static_cast<int>(device.queueFamily())));
    if (!control_->initialize())
        throw std::runtime_error("Qt Quick can't draw with this graphics card");
    const auto changed = [this] { changed_ = true; };
    QObject::connect(control_.get(), &QQuickRenderControl::renderRequested, control_.get(), changed);
    QObject::connect(control_.get(), &QQuickRenderControl::sceneChanged, control_.get(), changed);
}

QmlOverlay::~QmlOverlay() {
    // The window before its control: the other way round, what it made to draw into our image is never freed
    root_.reset();
    quick_.reset();
    control_.reset();
}

void QmlOverlay::polish() {
    control_->polishItems();
}

void QmlOverlay::update() {
    const Attachment& picture = renderer_.overlay().picture();
    if (version_ != renderer_.overlay().version()) {
        version_ = renderer_.overlay().version();
        changed_ = true;
        const QSize pixels(static_cast<int>(picture.extent().width),
                           static_cast<int>(picture.extent().height));
        auto target = QQuickRenderTarget::fromVulkanImage(picture.image(), VK_IMAGE_LAYOUT_UNDEFINED,
                                                          Overlay::kFormat, pixels);
        target.setDevicePixelRatio(window_.devicePixelRatio());
        quick_->setRenderTarget(target);
        quick_->setGeometry(QRect(QPoint(), window_.size()));
        quick_->contentItem()->setSize(window_.size());
        root_->setSize(window_.size());
    }
    if (!changed_)
        return;
    const auto start = std::chrono::steady_clock::now();
    // Before drawing: an animation asks for the next picture while this one is drawn
    changed_ = false;
    control_->polishItems();
    glass_ = GlassArea::panesIn(*quick_, window_.devicePixelRatio());
    control_->beginFrame();
    control_->sync();
    control_->render();
    control_->endFrame();
    timesDrawn_++;
    worstMs_ =
        std::max(worstMs_,
                 std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
}

bool QmlOverlay::deliver(QEvent* event) {
    Navigation& navigation = Navigation::instance();
    navigation.before(*event);
    const bool taken = QCoreApplication::sendEvent(quick_.get(), event) && event->isAccepted();
    return navigation.after(*event, taken);
}

void QmlOverlay::menuPads(const std::vector<InputDevice>& devices, double nowMs) {
    Navigation::instance().pads(devices, nowMs, [this](QKeyEvent& key) {
        return QCoreApplication::sendEvent(quick_.get(), &key) && key.isAccepted();
    });
}

} // namespace lcd
