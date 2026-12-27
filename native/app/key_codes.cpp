#include "app/key_codes.hpp"

#include <QGuiApplication>
#include <QKeyEvent>

#include <map>

using namespace Qt::StringLiterals;

namespace lcd {

namespace {

/// By the number the Linux kernel gives them (linux/input-event-codes.h)
const std::map<quint32, const char*> kPlaces{
    {1, "Escape"},
    {2, "Digit1"},
    {3, "Digit2"},
    {4, "Digit3"},
    {5, "Digit4"},
    {6, "Digit5"},
    {7, "Digit6"},
    {8, "Digit7"},
    {9, "Digit8"},
    {10, "Digit9"},
    {11, "Digit0"},
    {12, "Minus"},
    {13, "Equal"},
    {14, "Backspace"},
    {15, "Tab"},
    {16, "KeyQ"},
    {17, "KeyW"},
    {18, "KeyE"},
    {19, "KeyR"},
    {20, "KeyT"},
    {21, "KeyY"},
    {22, "KeyU"},
    {23, "KeyI"},
    {24, "KeyO"},
    {25, "KeyP"},
    {26, "BracketLeft"},
    {27, "BracketRight"},
    {28, "Enter"},
    {29, "ControlLeft"},
    {30, "KeyA"},
    {31, "KeyS"},
    {32, "KeyD"},
    {33, "KeyF"},
    {34, "KeyG"},
    {35, "KeyH"},
    {36, "KeyJ"},
    {37, "KeyK"},
    {38, "KeyL"},
    {39, "Semicolon"},
    {40, "Quote"},
    {41, "Backquote"},
    {42, "ShiftLeft"},
    {43, "Backslash"},
    {44, "KeyZ"},
    {45, "KeyX"},
    {46, "KeyC"},
    {47, "KeyV"},
    {48, "KeyB"},
    {49, "KeyN"},
    {50, "KeyM"},
    {51, "Comma"},
    {52, "Period"},
    {53, "Slash"},
    {54, "ShiftRight"},
    {55, "NumpadMultiply"},
    {56, "AltLeft"},
    {57, "Space"},
    {58, "CapsLock"},
    {59, "F1"},
    {60, "F2"},
    {61, "F3"},
    {62, "F4"},
    {63, "F5"},
    {64, "F6"},
    {65, "F7"},
    {66, "F8"},
    {67, "F9"},
    {68, "F10"},
    {69, "NumLock"},
    {70, "ScrollLock"},
    {71, "Numpad7"},
    {72, "Numpad8"},
    {73, "Numpad9"},
    {74, "NumpadSubtract"},
    {75, "Numpad4"},
    {76, "Numpad5"},
    {77, "Numpad6"},
    {78, "NumpadAdd"},
    {79, "Numpad1"},
    {80, "Numpad2"},
    {81, "Numpad3"},
    {82, "Numpad0"},
    {83, "NumpadDecimal"},
    {86, "IntlBackslash"},
    {87, "F11"},
    {88, "F12"},
    {89, "IntlRo"},
    {92, "Convert"},
    {93, "KanaMode"},
    {94, "NonConvert"},
    {96, "NumpadEnter"},
    {97, "ControlRight"},
    {98, "NumpadDivide"},
    {99, "PrintScreen"},
    {100, "AltRight"},
    {102, "Home"},
    {103, "ArrowUp"},
    {104, "PageUp"},
    {105, "ArrowLeft"},
    {106, "ArrowRight"},
    {107, "End"},
    {108, "ArrowDown"},
    {109, "PageDown"},
    {110, "Insert"},
    {111, "Delete"},
    {117, "NumpadEqual"},
    {119, "Pause"},
    {121, "NumpadComma"},
    {124, "IntlYen"},
    {125, "MetaLeft"},
    {126, "MetaRight"},
    {127, "ContextMenu"},
    {183, "F13"},
    {184, "F14"},
    {185, "F15"},
    {186, "F16"},
    {187, "F17"},
    {188, "F18"},
    {189, "F19"},
    {190, "F20"},
    {191, "F21"},
    {192, "F22"},
    {193, "F23"},
    {194, "F24"},
};

/// Where the system doesn't say the place: as on an American keyboard. Letters, digits and F keys are worked
/// out.
const std::map<int, const char*> kNamed{
    {Qt::Key_Escape, "Escape"},
    {Qt::Key_Tab, "Tab"},
    {Qt::Key_Backtab, "Tab"},
    {Qt::Key_Backspace, "Backspace"},
    {Qt::Key_Return, "Enter"},
    {Qt::Key_Enter, "NumpadEnter"},
    {Qt::Key_Insert, "Insert"},
    {Qt::Key_Delete, "Delete"},
    {Qt::Key_Home, "Home"},
    {Qt::Key_End, "End"},
    {Qt::Key_Left, "ArrowLeft"},
    {Qt::Key_Up, "ArrowUp"},
    {Qt::Key_Right, "ArrowRight"},
    {Qt::Key_Down, "ArrowDown"},
    {Qt::Key_PageUp, "PageUp"},
    {Qt::Key_PageDown, "PageDown"},
    {Qt::Key_Shift, "ShiftLeft"},
    {Qt::Key_Control, "ControlLeft"},
    {Qt::Key_Meta, "MetaLeft"},
    {Qt::Key_Alt, "AltLeft"},
    {Qt::Key_AltGr, "AltRight"},
    {Qt::Key_CapsLock, "CapsLock"},
    {Qt::Key_Space, "Space"},
    {Qt::Key_Apostrophe, "Quote"},
    {Qt::Key_Comma, "Comma"},
    {Qt::Key_Minus, "Minus"},
    {Qt::Key_Period, "Period"},
    {Qt::Key_Slash, "Slash"},
    {Qt::Key_Semicolon, "Semicolon"},
    {Qt::Key_Equal, "Equal"},
    {Qt::Key_BracketLeft, "BracketLeft"},
    {Qt::Key_Backslash, "Backslash"},
    {Qt::Key_BracketRight, "BracketRight"},
    {Qt::Key_QuoteLeft, "Backquote"},
};

/// Qt on X11 and Wayland gives the X server's numbers: the kernel's and 8
constexpr quint32 kFromKernel = 8;

} // namespace

std::string keyCodeOf(const QKeyEvent& event) {
    static const bool linuxPlaces = [] {
        const QString platform = QGuiApplication::platformName();
        return platform == "xcb"_L1 || platform.startsWith("wayland"_L1);
    }();
    if (const quint32 place = event.nativeScanCode(); linuxPlaces && place > kFromKernel) {
        const auto found = kPlaces.find(place - kFromKernel);
        return found == kPlaces.end() ? "" : found->second;
    }
    const int key = event.key();
    if (key >= Qt::Key_A && key <= Qt::Key_Z)
        return std::string("Key") + static_cast<char>('A' + (key - Qt::Key_A));
    if (key >= Qt::Key_0 && key <= Qt::Key_9)
        return (event.modifiers().testFlag(Qt::KeypadModifier) ? "Numpad" : "Digit") +
               std::to_string(key - Qt::Key_0);
    if (key >= Qt::Key_F1 && key <= Qt::Key_F24)
        return "F" + std::to_string(key - Qt::Key_F1 + 1);
    const auto found = kNamed.find(key);
    return found == kNamed.end() ? "" : found->second;
}

QString printedOn(const QKeyEvent& event) {
    static const std::map<int, QString> dead{
        {Qt::Key_Dead_Grave, u"`"_s},     {Qt::Key_Dead_Acute, u"´"_s},     {Qt::Key_Dead_Circumflex, u"^"_s},
        {Qt::Key_Dead_Tilde, u"~"_s},     {Qt::Key_Dead_Diaeresis, u"¨"_s}, {Qt::Key_Dead_Cedilla, u"¸"_s},
        {Qt::Key_Dead_Abovering, u"°"_s}, {Qt::Key_Dead_Caron, u"ˇ"_s},     {Qt::Key_Dead_Macron, u"¯"_s},
    };
    if (event.modifiers() != Qt::NoModifier)
        return {};
    if (const auto accent = dead.find(event.key()); accent != dead.end())
        return accent->second;
    const QString text = event.text().toUpper();
    return text.size() == 1 && text[0].isPrint() && !text[0].isSpace() ? text : QString();
}

} // namespace lcd
