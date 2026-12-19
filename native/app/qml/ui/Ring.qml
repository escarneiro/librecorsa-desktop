import QtQuick

// A ring around a rounded part, as CSS's outline or a shadow with spread and no blur: `offset` away from the part's
// edge, `thickness` wide. Put it in the part, which it fills.
Rectangle {
    /// The part's corner radius
    property real partRadius: 0
    property real offset: 0
    property real thickness: 1
    property color colour: Theme.volt

    anchors.fill: parent
    anchors.margins: -(offset + thickness)
    radius: partRadius + offset + thickness
    color: "transparent"
    border.width: thickness
    border.color: colour
}
