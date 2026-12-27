#include "app/focus_nav.hpp"

#include "app/ui_cues.hpp"

#include <QGuiApplication>
#include <QKeyEvent>
#include <QMetaMethod>
#include <QMouseEvent>
#include <QQmlEngine>
#include <QQuickWindow>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <functional>
#include <limits>
#include <optional>

namespace lcd {

namespace {

/// The enabled screens, oldest first
std::vector<FocusNav*>& owners() {
    static std::vector<FocusNav*> list;
    return list;
}

NavAttached* marks(const QQuickItem* item) {
    return item != nullptr ? qobject_cast<NavAttached*>(qmlAttachedPropertiesObject<Nav>(item, false)) : nullptr;
}

bool isTextEntry(const QObject* item) {
    return item != nullptr && (item->inherits("QQuickTextInput") || item->inherits("QQuickTextEdit"));
}

bool isTextArea(const QObject* item) {
    return item != nullptr && item->inherits("QQuickTextEdit");
}

bool isFlickable(const QObject* item) {
    return item != nullptr && item->inherits("QQuickFlickable");
}

bool inside(const QQuickItem* item, const QQuickItem* ancestor) {
    for (; item != nullptr; item = item->parentItem())
        if (item == ancestor)
            return true;
    return false;
}

QRectF sceneBox(const QQuickItem* item) {
    return item->mapRectToScene(QRectF(0, 0, item->width(), item->height()));
}

/// Shown and taking the focus. A part greyed out with a reason stays reachable: our parts grey themselves.
bool shown(const QQuickItem* item) {
    if (!item->isVisible() || !item->isEnabled())
        return false;
    return item->width() > 0 || item->height() > 0;
}

bool skipped(const QQuickItem* item, const QQuickItem* root) {
    for (; item != nullptr && item != root; item = item->parentItem())
        if (const NavAttached* m = marks(item); m != nullptr && m->skip)
            return true;
    return false;
}

/// What the arrows can land on inside `root`, in the order the page has them
void collect(QQuickItem* item, QQuickItem* root, bool withSkipped, std::vector<QQuickItem*>& out) {
    if (!item->isVisible())
        return;
    if (item != root && item->activeFocusOnTab() && shown(item) && (withSkipped || !skipped(item, root)))
        out.push_back(item);
    for (QQuickItem* child : item->childItems())
        collect(child, root, withSkipped, out);
}

std::vector<QQuickItem*> focusables(QQuickItem* root, bool withSkipped = false) {
    std::vector<QQuickItem*> out;
    if (root != nullptr)
        collect(root, root, withSkipped, out);
    return out;
}

/// The box a part is seen as: the lone control of a setting row is the whole row; a part that moves inside itself
/// (tabs, a segmented row) says where its cursor is with navBox()
QRectF boxOf(QQuickItem* item) {
    for (QQuickItem* p = item->parentItem(); p != nullptr; p = p->parentItem()) {
        const NavAttached* m = marks(p);
        if (m == nullptr || !m->row)
            continue;
        if (focusables(p).size() == 1)
            return sceneBox(p);
        break;
    }
    if (item->metaObject()->indexOfMethod("navBox()") >= 0) {
        QVariant box;
        QMetaObject::invokeMethod(item, "navBox", Q_RETURN_ARG(QVariant, box));
        if (box.canConvert<QRectF>())
            return item->mapRectToScene(box.toRectF());
    }
    return sceneBox(item);
}

bool canResume(const QQuickItem* item, const QQuickItem* zone) {
    return item != nullptr && shown(item) && inside(item, zone);
}

/// Scrolls every scrolling box around the part so that all of it shows, by the least (scrollIntoView, nearest)
void ensureVisible(QQuickItem* item) {
    const QRectF box = boxOf(item);
    for (QQuickItem* p = item->parentItem(); p != nullptr; p = p->parentItem()) {
        if (!isFlickable(p))
            continue;
        const QRectF r = p->mapRectFromScene(box);
        const auto scroll = [&](const char* at, const char* origin, const char* size, double start, double end,
                                double view) {
            double by = 0;
            if (start < 0)
                by = start;
            else if (end > view)
                by = std::min(end - view, start);
            if (by == 0)
                return;
            const double first = p->property(origin).toDouble();
            const double last = first + std::max(0.0, p->property(size).toDouble() - view);
            p->setProperty(at, std::clamp(p->property(at).toDouble() + by, first, last));
        };
        scroll("contentY", "originY", "contentHeight", r.top(), r.bottom(), p->height());
        scroll("contentX", "originX", "contentWidth", r.left(), r.right(), p->width());
    }
}

void focusOn(QQuickItem* item) {
    item->forceActiveFocus(Qt::TabFocusReason);
    ensureVisible(item);
}

/// The topmost part at a point of the scene, inside `item`
QQuickItem* itemAt(QQuickItem* item, QPointF scenePoint) {
    if (!item->isVisible())
        return nullptr;
    const bool here = item->contains(item->mapFromScene(scenePoint));
    if (item->clip() && !here)
        return nullptr;
    QList<QQuickItem*> children = item->childItems();
    std::ranges::stable_sort(children, [](const QQuickItem* a, const QQuickItem* b) { return a->z() < b->z(); });
    for (auto c = children.crbegin(); c != children.crend(); ++c)
        if (QQuickItem* hit = itemAt(*c, scenePoint))
            return hit;
    return here ? item : nullptr;
}

/// The web's NAV_KEY_MS and GESTURE_MS: a focus landing this soon after an arrow is the player moving, and
/// one that follows the mouse this soon after a key isn't
constexpr double kDirectionMs = 80.0;
constexpr double kGestureMs = 150.0;

double steadyMs() {
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

bool invoke(QQuickItem* item, const char* method) {
    const QByteArray signature = QByteArray(method) + "()";
    if (item->metaObject()->indexOfMethod(signature.constData()) < 0)
        return false;
    return QMetaObject::invokeMethod(item, method);
}

std::optional<NavDir> dirOf(int key) {
    switch (key) {
    case Qt::Key_Up:
        return NavDir::Up;
    case Qt::Key_Down:
        return NavDir::Down;
    case Qt::Key_Left:
        return NavDir::Left;
    case Qt::Key_Right:
        return NavDir::Right;
    default:
        return std::nullopt;
    }
}

std::optional<NavDir> dirNamed(const QString& name) {
    if (name == QLatin1String("up"))
        return NavDir::Up;
    if (name == QLatin1String("down"))
        return NavDir::Down;
    if (name == QLatin1String("left"))
        return NavDir::Left;
    if (name == QLatin1String("right"))
        return NavDir::Right;
    return std::nullopt;
}

} // namespace

QQuickItem* activeFocusItem() {
    const FocusNav* top = FocusNav::top();
    if (top == nullptr || top->root() == nullptr || top->root()->window() == nullptr)
        return nullptr;
    return top->root()->window()->activeFocusItem();
}

int nearestBox(const QRectF& from, const std::vector<QRectF>& boxes, NavDir dir) {
    const auto box = [](const QRectF& r) { return NavBox{r.left(), r.top(), r.width(), r.height()}; };
    std::vector<NavBox> list;
    list.reserve(boxes.size());
    for (const QRectF& r : boxes)
        list.push_back(box(r));
    return nearestBox(box(from), list, dir);
}

// ---- FocusNav ----

FocusNav::FocusNav(QObject* parent) : QObject(parent) {}

FocusNav::~FocusNav() {
    leave();
}

void FocusNav::setRoot(QQuickItem* root) {
    if (root_ == root)
        return;
    root_ = root;
    lastIn_.clear();
    emit rootChanged();
}

void FocusNav::setEnabled(bool enabled) {
    if (enabled_ == enabled)
        return;
    enabled_ = enabled;
    if (complete_) {
        if (enabled)
            join();
        else
            leave();
    }
    emit enabledChanged();
}

void FocusNav::componentComplete() {
    complete_ = true;
    if (enabled_)
        join();
}

void FocusNav::join() {
    auto& list = owners();
    if (std::ranges::find(list, this) == list.end())
        list.push_back(this);
    if (!autoFocus_)
        return;
    // Once the screen is laid out: start on its entry, so a pad sees where it is at once
    QMetaObject::invokeMethod(
        this,
        [this] {
            if (root_ == nullptr || root_->window() == nullptr)
                return;
            const QQuickItem* now = root_->window()->activeFocusItem();
            if (now != nullptr && inside(now, root_) && now != root_)
                return;
            if (QQuickItem* entry = entryOf(root_))
                entry->forceActiveFocus(Qt::OtherFocusReason);
        },
        Qt::QueuedConnection);
}

void FocusNav::leave() {
    std::erase(owners(), this);
}

FocusNav* FocusNav::top() {
    return owners().empty() ? nullptr : owners().back();
}

bool FocusNav::connected(void (FocusNav::*signal)()) const {
    return isSignalConnected(QMetaMethod::fromSignal(signal));
}

QQuickItem* FocusNav::active() const {
    if (root_ == nullptr || root_->window() == nullptr)
        return nullptr;
    QQuickItem* item = root_->window()->activeFocusItem();
    for (QQuickItem* p = item; p != nullptr && p != root_; p = p->parentItem())
        if (p->activeFocusOnTab())
            return inside(p, root_) ? p : nullptr;
    return nullptr;
}

bool FocusNav::typing() const {
    return root_ != nullptr && root_->window() != nullptr && isTextEntry(root_->window()->activeFocusItem());
}

void FocusNav::remember(QQuickItem* item) {
    if (root_ == nullptr || item == nullptr || !inside(item, root_))
        return;
    QQuickItem* part = active();
    if (part == nullptr)
        return;
    for (QQuickItem* p = part->parentItem(); p != nullptr && p != root_; p = p->parentItem())
        if (const NavAttached* m = marks(p); m != nullptr && !m->zone.isEmpty())
            lastIn_[p] = {p, part};
    lastIn_[root_] = {root_.data(), part};
}

QQuickItem* FocusNav::entryOf(QQuickItem* zone) const {
    if (const auto last = lastIn_.find(zone);
        last != lastIn_.end() && last->second.first == zone && canResume(last->second.second, zone))
        return last->second.second;
    const auto items = focusables(zone);
    for (QQuickItem* item : items)
        if (const NavAttached* m = marks(item); m != nullptr && m->entry)
            return item;
    for (QQuickItem* item : items)
        if (const NavAttached* m = marks(item); m != nullptr && m->chosen)
            return item;
    return items.empty() ? nullptr : items.front();
}

QQuickItem* FocusNav::landingFor(QQuickItem* target, QQuickItem* from) const {
    // The outermost zone being entered resumes where it was left, else starts at its entry
    QQuickItem* entered = nullptr;
    for (QQuickItem* z = target; z != nullptr && z != root_; z = z->parentItem()) {
        const NavAttached* m = marks(z);
        if (m == nullptr || m->zone.isEmpty() || z == target)
            continue;
        if (inside(from, z))
            break;
        entered = z;
    }
    if (entered != nullptr) {
        if (const auto last = lastIn_.find(entered);
            last != lastIn_.end() && last->second.first == entered && canResume(last->second.second, entered))
            return last->second.second;
        for (QQuickItem* item : focusables(entered))
            if (const NavAttached* m = marks(item); m != nullptr && m->entry)
                return item;
    }
    return target;
}

QQuickItem* FocusNav::zoneNamed(const QString& name) const {
    std::vector<QQuickItem*> stack{root_.data()};
    while (!stack.empty()) {
        QQuickItem* item = stack.back();
        stack.pop_back();
        if (const NavAttached* m = marks(item); m != nullptr && m->zone == name)
            return item;
        const auto children = item->childItems();
        for (auto c = children.crbegin(); c != children.crend(); ++c)
            stack.push_back(*c);
    }
    return nullptr;
}

bool FocusNav::focusZone(const QString& name) {
    if (root_ == nullptr)
        return false;
    QQuickItem* zone = zoneNamed(name);
    // A zone may be one part itself: a nav list, a tab strip
    QQuickItem* entry = zone == nullptr ? nullptr : zone->activeFocusOnTab() && zone->isVisible() ? zone : entryOf(zone);
    if (entry == nullptr)
        return false;
    focusOn(entry);
    return true;
}

bool FocusNav::focusInZone(const QString& name) const {
    QQuickItem* zone = root_ != nullptr ? zoneNamed(name) : nullptr;
    return zone != nullptr && root_->window() != nullptr && inside(root_->window()->activeFocusItem(), zone);
}

bool FocusNav::partsAbove(const QString& name) const {
    QQuickItem* zone = root_ != nullptr ? zoneNamed(name) : nullptr;
    const QQuickItem* part = active();
    if (zone == nullptr || part == nullptr)
        return false;
    const qreal top = part->mapRectToScene(part->boundingRect()).top();
    return std::ranges::any_of(focusables(zone), [top](const QQuickItem* item) {
        return item->mapRectToScene(item->boundingRect()).bottom() <= top + 2;
    });
}

bool FocusNav::takeKey(int code, int modifiers, bool autoRepeat) {
    QKeyEvent event(QEvent::KeyPress, code, Qt::KeyboardModifiers(modifiers), QString(), autoRepeat);
    return key(&event, Navigation::instance().sendingPad());
}

bool FocusNav::move(const QString& dir) {
    const auto way = dirNamed(dir);
    return way && move(*way);
}

bool FocusNav::move(NavDir dir) {
    if (root_ == nullptr)
        return false;
    QQuickItem* from = active();
    if (from == nullptr) {
        QQuickItem* entry = entryOf(root_);
        if (entry != nullptr)
            focusOn(entry);
        return entry != nullptr;
    }
    const auto items = focusables(root_);
    std::vector<QRectF> boxes;
    boxes.reserve(items.size());
    for (QQuickItem* item : items)
        boxes.push_back(boxOf(item));
    const int i = nearestBox(boxOf(from), boxes, dir);
    if (i < 0)
        return false;
    focusOn(landingFor(items[static_cast<std::size_t>(i)], from));
    return true;
}

void FocusNav::scrollPast(QQuickItem* from, NavDir dir) {
    for (QQuickItem* p = from != nullptr ? from : root_.data(); p != nullptr; p = p->parentItem()) {
        if (!isFlickable(p))
            continue;
        const double at = p->property("contentY").toDouble();
        const double first = p->property("originY").toDouble();
        const double last = first + std::max(0.0, p->property("contentHeight").toDouble() - p->height());
        const double room = dir == NavDir::Down ? last - at : at - first;
        if (room < 1)
            continue;
        // About an arrow key's own pace while held
        p->setProperty("contentY", at + (dir == NavDir::Down ? 1 : -1) * std::min(room, 120.0));
        return;
    }
}

bool FocusNav::goBack() {
    if (!connected(&FocusNav::back))
        return false;
    emit back();
    return true;
}

void FocusNav::press() {
    QQuickItem* item = active();
    if (item == nullptr) {
        move(NavDir::Down);
        return;
    }
    QQuickItem* focus = root_->window()->activeFocusItem();
    if (isTextEntry(focus)) {
        invoke(focus, "selectAll");
        return;
    }
    // Parts take Enter themselves; one that didn't is pressed as a click would
    for (const char* method : {"press", "choose", "flip"})
        if (invoke(item, method))
            return;
}

bool FocusNav::resetRow() {
    for (QQuickItem* p = active(); p != nullptr && p != root_; p = p->parentItem()) {
        const NavAttached* m = marks(p);
        if (m == nullptr || !m->row)
            continue;
        for (QQuickItem* item : focusables(p, true))
            if (const NavAttached* r = marks(item); r != nullptr && r->rowReset)
                return invoke(item, "press");
        return false;
    }
    return false;
}

void FocusNav::leaveTextField() {
    QQuickItem* field = root_ != nullptr && root_->window() != nullptr ? root_->window()->activeFocusItem() : nullptr;
    if (field == nullptr)
        return;
    const auto items = focusables(root_);
    const auto at = std::ranges::find_if(items, [&](QQuickItem* x) { return inside(field, x) || inside(x, field); });
    QQuickItem* next = nullptr;
    if (at != items.end()) {
        const auto after = std::find_if(std::next(at), items.end(), [](QQuickItem* x) { return !isTextEntry(x); });
        if (after != items.end())
            next = *after;
        else
            for (auto b = std::make_reverse_iterator(at); b != items.rend() && next == nullptr; ++b)
                if (!isTextEntry(*b))
                    next = *b;
    }
    if (next != nullptr)
        focusOn(next);
    else
        field->setFocus(false);
}

bool FocusNav::key(QKeyEvent* event, bool fromPad) {
    if (root_ == nullptr || root_->window() == nullptr)
        return false;
    if ((event->modifiers() & (Qt::AltModifier | Qt::ControlModifier | Qt::MetaModifier)) != 0)
        return false;
    QQuickItem* focus = root_->window()->activeFocusItem();
    // The focus is somewhere else: an open list's own popup, say
    if (focus != nullptr && !inside(focus, root_) && focus != root_->window()->contentItem())
        return false;
    QQuickItem* part = active();
    const NavAttached* m = marks(part);
    const bool text = isTextEntry(focus);
    const bool typing = text || (m != nullptr && m->picker);
    const bool repeat = event->isAutoRepeat();

    if (const auto dir = dirOf(event->key())) {
        // A text area's arrows move its caret, all four, and a text field's left and right
        if (!fromPad && isTextArea(focus))
            return false;
        if (!fromPad && text && (*dir == NavDir::Left || *dir == NavDir::Right))
            return false;
        if (moveHandler_.isCallable()) {
            static const QString names[] = {"up", "down", "left", "right"};
            if (moveHandler_.call({names[static_cast<int>(*dir)]}).toBool())
                return true;
        }
        if (!move(*dir) && (*dir == NavDir::Up || *dir == NavDir::Down))
            scrollPast(part, *dir);
        return true;
    }
    switch (event->key()) {
    case Qt::Key_Return:
    case Qt::Key_Enter:
        if (text && !fromPad)
            return false;
        press();
        return true;
    case Qt::Key_Escape:
        if (!keyboardBack_ && !fromPad)
            return false;
        if (text) {
            leaveTextField();
            return true;
        }
        return goBack();
    case Qt::Key_Backspace:
        return !typing && goBack();
    case Qt::Key_Delete:
        return rowReset_ && !typing && !repeat && resetRow();
    case Qt::Key_Q:
    case Qt::Key_E:
    case Qt::Key_Y: {
        if (typing || repeat)
            return false;
        const auto signal = event->key() == Qt::Key_Q   ? &FocusNav::previousTab
                            : event->key() == Qt::Key_E ? &FocusNav::nextTab
                                                        : &FocusNav::alt;
        if (!connected(signal))
            return false;
        std::invoke(signal, this);
        return true;
    }
    case Qt::Key_Z:
    case Qt::Key_C:
    case Qt::Key_PageUp:
    case Qt::Key_PageDown: {
        if (typing || repeat || !isSignalConnected(QMetaMethod::fromSignal(&FocusNav::pageTurned)))
            return false;
        emit pageTurned(event->key() == Qt::Key_Z || event->key() == Qt::Key_PageUp ? -1 : 1);
        return true;
    }
    default:
        return false;
    }
}

void FocusNav::padPress(MenuButton button) {
    switch (button) {
    case MenuButton::Start:
        emit start();
        break;
    case MenuButton::PreviousTab:
        emit previousTab();
        break;
    case MenuButton::NextTab:
        emit nextTab();
        break;
    case MenuButton::Reset:
        if (rowReset_)
            resetRow();
        else
            emit secondary();
        break;
    case MenuButton::Alt:
        emit alt();
        break;
    case MenuButton::PageBack:
        emit pageTurned(-1);
        break;
    case MenuButton::PageOn:
        emit pageTurned(1);
        break;
    case MenuButton::Up:
    case MenuButton::Down:
    case MenuButton::Left:
    case MenuButton::Right: {
        const NavDir dir = static_cast<NavDir>(static_cast<int>(button));
        if (!move(dir) && (dir == NavDir::Up || dir == NavDir::Down))
            scrollPast(active(), dir);
        break;
    }
    case MenuButton::Accept:
        press();
        break;
    case MenuButton::Back:
        if (typing())
            leaveTextField();
        else
            goBack();
        break;
    }
}

void FocusNav::hover(QPointF scenePoint) {
    if (root_ == nullptr || root_->window() == nullptr)
        return;
    QQuickItem* focus = root_->window()->activeFocusItem();
    const NavAttached* held = marks(active());
    if (isTextEntry(focus) || (held != nullptr && held->picker))
        return;
    QQuickItem* hit = itemAt(root_->window()->contentItem(), scenePoint);
    QQuickItem* part = nullptr;
    for (QQuickItem* p = hit; p != nullptr && p != root_; p = p->parentItem())
        if (p->activeFocusOnTab()) {
            part = p;
            break;
        }
    if (part != nullptr && (!inside(part, root_) || isTextEntry(part) || !shown(part)))
        part = nullptr;
    if (const NavAttached* m = marks(part); m != nullptr && !m->hover)
        part = nullptr;
    // Only on entering a part: one the keys moved away from keeps its place under a pointer moving inside it
    if (part == hovered_)
        return;
    hovered_ = part;
    if (part != nullptr && !inside(focus, part))
        part->forceActiveFocus(Qt::MouseFocusReason);
}

// ---- Navigation ----

Navigation& Navigation::instance() {
    static Navigation navigation;
    return navigation;
}

QString Navigation::mode() const {
    switch (mode_) {
    case Mode::Keyboard:
        return QStringLiteral("keyboard");
    case Mode::Pad:
        return QStringLiteral("pad");
    case Mode::Pointer:
        break;
    }
    return QStringLiteral("pointer");
}

QString Navigation::family() const {
    switch (family_) {
    case PadFamily::PlayStation:
        return QStringLiteral("playstation");
    case PadFamily::Generic:
        return QStringLiteral("generic");
    case PadFamily::Xbox:
        break;
    }
    return QStringLiteral("xbox");
}

void Navigation::set(Mode mode, PadFamily family) {
    if (mode == mode_ && family == family_)
        return;
    mode_ = mode;
    family_ = family;
    emit modeChanged();
}

bool Navigation::focusZone(QQuickItem* from, const QString& name) {
    for (auto o = owners().crbegin(); o != owners().crend(); ++o)
        if ((*o)->root() != nullptr && inside(from, (*o)->root()))
            return (*o)->focusZone(name);
    return false;
}

bool Navigation::focusFirst(QQuickItem* box) {
    const auto items = focusables(box);
    if (items.empty())
        return false;
    focusOn(items.front());
    return true;
}

int Navigation::nearest(const QRectF& from, const QVariantList& boxes, const QString& dir) const {
    const auto way = dirNamed(dir);
    if (!way)
        return -1;
    std::vector<QRectF> list;
    list.reserve(static_cast<std::size_t>(boxes.size()));
    for (const QVariant& box : boxes)
        list.push_back(box.toRectF());
    return nearestBox(from, list, *way);
}

void Navigation::attach(QQuickWindow& window) {
    window_ = &window;
    QObject::connect(&window, &QQuickWindow::activeFocusItemChanged, this, [this] {
        if (window_ == nullptr)
            return;
        for (FocusNav* owner : owners())
            owner->remember(window_->activeFocusItem());
        focusMoved();
    });
}

void Navigation::focusMoved() {
    const FocusNav* top = FocusNav::top();
    QQuickItem* part = top != nullptr ? top->active() : nullptr;
    if (part == lastPart_)
        return;
    lastPart_ = part;
    if (part == nullptr)
        return;
    // Anything else is the page moving the focus, or a press landing on its part: silent
    const double now = steadyMs();
    if (now - directionAt_ < kDirectionMs)
        UiCues::instance().moved(part, false);
    else if (hovering_ && now - keyAt_ > kGestureMs)
        UiCues::instance().moved(part, true);
}

bool Navigation::onDisabledPart(QPointF scenePoint) const {
    if (window_ == nullptr)
        return false;
    for (const QQuickItem* p = itemAt(window_->contentItem(), scenePoint); p != nullptr; p = p->parentItem())
        if (p->activeFocusOnTab())
            return !p->isEnabled();
    return false;
}

void Navigation::before(const QEvent& event) {
    switch (event.type()) {
    case QEvent::KeyPress: {
        set(Mode::Keyboard, family_);
        const auto& key = static_cast<const QKeyEvent&>(event);
        keyAt_ = steadyMs();
        if (dirOf(key.key()) || key.key() == Qt::Key_Tab || key.key() == Qt::Key_Backtab)
            directionAt_ = keyAt_;
        const bool typing = window_ != nullptr && isTextEntry(window_->activeFocusItem());
        if (!key.isAutoRepeat() &&
            (key.key() == Qt::Key_Escape || (key.key() == Qt::Key_Backspace && !typing)))
            UiCues::instance().backPressed(window_);
        break;
    }
    case QEvent::MouseButtonPress: {
        set(Mode::Pointer, family_);
        const auto& press = static_cast<const QMouseEvent&>(event);
        if (press.button() == Qt::LeftButton && onDisabledPart(press.scenePosition()))
            UiCues::instance().cue(QStringLiteral("refuse"));
        break;
    }
    case QEvent::MouseMove: {
        // Some mice jitter by a pixel or two while a pad is in use
        const QPointF at = static_cast<const QMouseEvent&>(event).scenePosition();
        if (lastPointer_.x() >= 0 && std::hypot(at.x() - lastPointer_.x(), at.y() - lastPointer_.y()) < 6)
            break;
        lastPointer_ = at;
        set(Mode::Pointer, family_);
        break;
    }
    default:
        break;
    }
}

bool Navigation::after(QEvent& event, bool taken) {
    FocusNav* top = FocusNav::top();
    if (top == nullptr)
        return taken;
    if (event.type() == QEvent::KeyPress && !taken)
        return top->key(static_cast<QKeyEvent*>(&event), false);
    if (event.type() == QEvent::MouseMove) {
        const QPointF at = static_cast<const QMouseEvent&>(event).scenePosition();
        // A press counts too: where a click rests while the page moves under it (see FocusNav::hover)
        if (at != lastMove_) {
            lastMove_ = at;
            hovering_ = true;
            top->hover(at);
            hovering_ = false;
        }
    } else if (event.type() == QEvent::MouseButtonPress) {
        lastMove_ = static_cast<const QMouseEvent&>(event).scenePosition();
    }
    return taken;
}

void Navigation::pads(const std::vector<InputDevice>& devices, double nowMs,
                      const std::function<bool(QKeyEvent&)>& send) {
    const auto presses = reader_.poll(devices, nowMs, FocusNav::top() != nullptr && !held_);
    if (const auto woke = reader_.woke()) {
        const auto device = std::ranges::find(devices, *woke, &InputDevice::id);
        if (device != devices.end())
            set(Mode::Pad, padFamilyOf(*device));
    }
    for (const MenuPress& press : presses)
        padPress(press, send);
}

void Navigation::padPress(const MenuPress& press, const std::function<bool(QKeyEvent&)>& send) {
    FocusNav* top = FocusNav::top();
    if (top == nullptr)
        return;
    // The parts take the pad's arrows, A and B as keys (a slider steps, an open list moves), and what they leave
    // comes back here. A text field's caret is no pad's: the pad moves on.
    int key = 0;
    keyAt_ = steadyMs();
    if (press.button <= MenuButton::Right)
        directionAt_ = keyAt_;
    else if (press.button == MenuButton::Back)
        UiCues::instance().backPressed(window_);
    switch (press.button) {
    case MenuButton::Up:
        key = Qt::Key_Up;
        break;
    case MenuButton::Down:
        key = Qt::Key_Down;
        break;
    case MenuButton::Left:
        key = Qt::Key_Left;
        break;
    case MenuButton::Right:
        key = Qt::Key_Right;
        break;
    case MenuButton::Accept:
        key = Qt::Key_Return;
        break;
    case MenuButton::Back:
        key = Qt::Key_Escape;
        break;
    default:
        top->padPress(press.button);
        return;
    }
    if (top->typing()) {
        top->padPress(press.button);
        return;
    }
    const Qt::KeyboardModifiers modifiers = press.big ? Qt::ShiftModifier : Qt::NoModifier;
    QKeyEvent down(QEvent::KeyPress, key, modifiers);
    sendingPad_ = true;
    const bool taken = send(down);
    sendingPad_ = false;
    if (!taken)
        top->key(&down, true);
    QKeyEvent up(QEvent::KeyRelease, key, modifiers);
    send(up);
}

} // namespace lcd
