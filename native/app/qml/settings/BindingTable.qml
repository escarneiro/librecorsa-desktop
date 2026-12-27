import QtQuick

// The rows of a table of keys or buttons: two side by side where there is room
Grid {
    readonly property real cell: columns > 1 ? (width - columnSpacing) / 2 : width

    width: parent ? parent.width : implicitWidth
    columns: width > 860 ? 2 : 1
    columnSpacing: 32
    rowSpacing: 4
}
