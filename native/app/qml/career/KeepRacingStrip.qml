import QtQuick
import "../ui"

Well {
    id: strip

    required property QtObject careers
    property var last: ({})

    visible: !!last && !!last.words
    height: visible ? 62 : 0

    UiText {
        id: title

        x: 15
        anchors.verticalCenter: parent.verticalCenter
        role: "rowLabel"
        size: 13
        text: "Keep racing"
    }
    UiText {
        anchors.left: title.right
        anchors.leftMargin: 12
        anchors.right: links.left
        anchors.rightMargin: 12
        anchors.verticalCenter: parent.verticalCenter
        role: "hint"
        elide: Text.ElideRight
        text: strip.last ? strip.last.words || "" : ""
    }
    KeepRacing {
        id: links

        anchors.right: parent.right
        anchors.rightMargin: 15
        anchors.verticalCenter: parent.verticalCenter
        careers: strip.careers
        last: strip.last
    }
}
