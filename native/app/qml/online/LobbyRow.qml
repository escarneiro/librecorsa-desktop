pragma ComponentBehavior: Bound

import QtQuick
import LibreCorsa.Native
import "../ui"

// One of a room's settings (the web's LobbyRow): the host's control for it while the room is open, else label and
// value on one line, so that a guest takes in the whole race at a glance
Item {
    id: row

    required property QtObject room
    /// As `RoomModel.set` takes it
    required property string name
    property string label
    property string hint
    /// "select", "segmented", "toggle", "stepper", "slider"; "" for one that is only read
    property string kind: "select"
    /// [{ id, label }]
    property var options: []
    property bool editable: false
    property int from: 1
    property int to: 50
    // Of a slider
    property int usual: 0
    property var format: v => String(v)

    readonly property string value: String(room.choices[name] ?? "")
    /// How it reads
    property string shown: {
        if (kind === "toggle")
            return value === "on" ? "On" : "Off";
        const option = options.find(o => o.id === value);
        return option ? option.label : value;
    }
    readonly property bool changes: editable && kind !== ""

    function choose(value) {
        room.set(name, String(value));
    }

    width: parent ? parent.width : 0
    implicitHeight: changes ? setting.implicitHeight : 36

    SettingRow {
        id: setting

        visible: row.changes
        label: row.label
        hint: row.hint

        Loader {
            active: row.changes
            sourceComponent: ({ select: choices, segmented: segments, toggle: toggle, stepper: stepper, slider: slider })[row.kind] ?? null
        }
    }
    Component {
        id: choices

        Select {
            objectName: "room-" + row.name
            inRow: true
            value: row.value
            options: row.options
            onChosen: id => row.choose(id)
        }
    }
    Component {
        id: segments

        Segmented {
            objectName: "room-" + row.name
            inRow: true
            value: row.value
            options: row.options
            onChosen: id => row.choose(id)
        }
    }
    Component {
        id: toggle

        Toggle {
            objectName: "room-" + row.name
            inRow: true
            checked: row.value === "on"
            onToggled: on => row.choose(on ? "on" : "off")
        }
    }
    Component {
        id: stepper

        Stepper {
            objectName: "room-" + row.name
            inRow: true
            from: row.from
            to: row.to
            value: Number(row.value)
            onMoved: value => row.choose(value)
        }
    }

    Component {
        id: slider

        Slider {
            objectName: "room-" + row.name
            from: row.from
            to: row.to
            bigStep: 5
            defaultValue: row.usual
            format: row.format
            value: Number(row.value)
            onMoved: value => row.choose(value)
        }
    }

    Item {
        visible: !row.changes
        anchors.fill: parent

        UiText {
            id: caption

            anchors.verticalCenter: parent.verticalCenter
            size: 14
            weight: 500
            color: Theme.slate
            text: row.label
        }
        UiText {
            objectName: "roomRead-" + row.name
            anchors.verticalCenter: parent.verticalCenter
            anchors.right: parent.right
            width: parent.width - caption.width - 16
            horizontalAlignment: Text.AlignRight
            elide: Text.ElideRight
            size: 15
            weight: 600
            color: Theme.chalk
            text: row.shown
        }
        Rectangle {
            anchors.bottom: parent.bottom
            width: parent.width
            height: 1
            color: Theme.white(0.05)
        }
    }
}
