import QtQuick

// What is printed over a broadcast's cards: thin slanted lines (the web's `lc-show-stripes`), or with `halftone` small
// dots over a light that fades from the top, or with `dotted` smaller ones alone
ShaderEffect {
    property color ink: Theme.alpha(Theme.chalk, 0.035)
    property bool halftone: false
    property bool dotted: false
    /// Of the part's rounded top right corner
    property real corner: 0

    readonly property size itemSize: Qt.size(width, height)
    readonly property vector4d colour: Qt.vector4d(ink.r, ink.g, ink.b, ink.a)
    readonly property real dots: dotted ? 2 : halftone ? 1 : 0

    fragmentShader: "qrc:/qml/ui/shaders/print.frag.qsb"
}
