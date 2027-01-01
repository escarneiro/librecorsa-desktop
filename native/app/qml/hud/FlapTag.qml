import QtQuick
import "../ui"

// The moving wing's state on a small plate: filled while it is open, framed while it may open here or a press is kept
// (HudModel::flaps)
Rectangle {
    id: tag

    required property var flaps
    /// Shut and not allowed to open: what it stands on, its frame and its word
    property color idle: "transparent"
    property color idleEdge: "transparent"
    property color idleInk: Theme.slate
    property bool withIcon: false
    property real size: 10
    property real tracking: 0.08
    property real pad: 5
    readonly property bool open: flaps.open === true
    readonly property bool ready: flaps.armed === true || flaps.queued === true
    readonly property color ink: open ? Theme.void_ : ready ? Theme.info : idleInk

    objectName: "flapTag"
    width: row.width + pad * 2
    height: 16
    color: open ? Theme.info : ready ? "transparent" : idle
    border.width: 1
    border.color: open || ready ? Theme.info : idleEdge

    Row {
        id: row

        anchors.centerIn: parent
        spacing: 4

        Icon {
            visible: tag.withIcon
            anchors.verticalCenter: parent.verticalCenter
            name: tag.open ? "drsOpen" : "drsClosed"
            size: 12
            colour: tag.ink
        }
        Tight {
            anchors.verticalCenter: parent.verticalCenter
            text: tag.flaps.label ?? ""
            size: tag.size
            weight: 800
            tracking: tag.tracking
            font.capitalization: Font.AllUppercase
            color: tag.ink
        }
    }
}
