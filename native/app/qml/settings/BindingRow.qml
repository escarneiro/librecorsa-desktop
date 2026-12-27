import QtQuick
import "../ui"

// An action in a table of keys or buttons, marked while it waits for one (the web's LISTENING_ROW)
Item {
    id: row

    property alias label: setting.label
    property alias hint: setting.hint
    property alias disabled: setting.disabled
    property alias reason: setting.reason
    /// It differs from what it starts as, and `reset` puts that back
    property alias changed: setting.changed
    property bool listening: false
    default property alias control: setting.control

    signal reset

    implicitWidth: 300
    implicitHeight: setting.implicitHeight

    Rectangle {
        x: -8
        width: parent.width + 16
        height: parent.height
        radius: Theme.rowRadius
        color: Theme.alpha(Theme.volt, 0.06)
        border.width: 1
        border.color: Theme.alpha(Theme.volt, 0.25)
        visible: row.listening
    }
    SettingRow {
        id: setting

        height: parent.height
        resettable: true
        onReset: row.reset()
    }
}
