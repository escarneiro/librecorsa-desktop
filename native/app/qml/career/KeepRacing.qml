import QtQuick
import LibreCorsa.Native
import "../ui"

// Out again in a season's car on its last circuit, outside the career
Row {
    id: links

    required property QtObject careers
    /// {car, circuit, words, missing}
    property var last: ({})

    readonly property bool there: !!last && !!last.words
    visible: there
    spacing: 8

    Button {
        text: "Practice"
        icon: "lapTimes"
        reason: links.last && links.last.missing ? "Its car or circuit isn't installed." : ""
        onClicked: links.careers.keepRacing(links.last.car, links.last.circuit, false)
    }
    Button {
        text: "AI race"
        icon: "race"
        reason: links.last && links.last.missing ? "Its car or circuit isn't installed." : ""
        onClicked: links.careers.keepRacing(links.last.car, links.last.circuit, true)
    }
}
