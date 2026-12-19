import QtQuick

// The web's box-shadow on a rounded part, laid over its parent: `anchors.fill` the part, then x, y, blur (CSS blur
// radius), spread and colour as CSS has them. Outside the part only, as CSS draws it, so a see-through part isn't
// darkened; `inset` draws it inside only.
Item {
    id: root

    property real radius: 0
    property real offsetX: 0
    property real offsetY: 0
    property real blur: 0
    property real spread: 0
    property color colour: "black"
    property bool inset: false

    /// Room around the part for what it casts
    readonly property real reach: inset ? 0 : blur + Math.abs(spread) + Math.max(Math.abs(offsetX), Math.abs(offsetY)) + 2

    ShaderEffect {
        x: -root.reach
        y: -root.reach
        width: root.width + 2 * root.reach
        height: root.height + 2 * root.reach

        readonly property size itemSize: Qt.size(width, height)
        readonly property vector4d box: Qt.vector4d(root.reach, root.reach, root.reach + root.width, root.reach + root.height)
        readonly property real radius: root.radius
        readonly property vector4d shadow: Qt.vector4d(root.offsetX, root.offsetY, root.blur / 2, root.spread)
        readonly property vector4d colour: Qt.vector4d(root.colour.r, root.colour.g, root.colour.b, root.colour.a)
        readonly property real inset: root.inset ? 1 : 0

        fragmentShader: "qrc:/qml/ui/shaders/box_shadow.frag.qsb"
    }
}
