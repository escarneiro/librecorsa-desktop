import QtQuick

// A photo-like dark block, the ground the parts live on (kit_scene.frag); its children go inside its 1 px border
// and 24 px of padding
Item {
    id: scene

    default property alias content: body.data
    property real padding: 25

    implicitHeight: body.childrenRect.height + 2 * padding

    ShaderEffect {
        anchors.fill: parent

        readonly property size itemSize: Qt.size(width, height)
        readonly property real radius: 26

        fragmentShader: "qrc:/qml/kit/kit_scene.frag.qsb"
    }
    Rectangle {
        anchors.fill: parent
        radius: 26
        color: "transparent"
        border.width: 1
        border.color: Qt.rgba(1, 1, 1, 0.07)
    }
    Item {
        id: body

        anchors.fill: parent
        anchors.margins: scene.padding
    }
}
