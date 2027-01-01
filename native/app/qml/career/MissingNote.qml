import QtQuick
import "../ui"

// Why a round can't be driven here; and when the content server has what it is missing, a way to fetch it
Rectangle {
    id: note

    /// {title, text, packages, size}; empty for nothing to say
    property var missing: ({})
    /// The career's model, which downloads
    property var careers: null

    readonly property var packages: missing && missing.packages ? missing.packages : []
    // Its news come with downloadsChanged
    property var going: ({ state: "" })
    readonly property bool busy: ["queued", "downloading", "checking"].indexOf(going.state) >= 0

    function follow() {
        going = note.careers && note.packages.length > 0 ? note.careers.downloading(note.packages) : ({ state: "" });
    }

    objectName: "careerMissing"
    visible: !!missing && !!missing.title
    height: visible ? words.height + 24 : 0
    radius: Theme.rowRadius
    color: Theme.alpha(Theme.caution, 0.08)
    border.width: 1
    border.color: Theme.alpha(Theme.caution, 0.4)
    onPackagesChanged: follow()
    Component.onCompleted: follow()

    Connections {
        target: note.careers
        function onDownloadsChanged() { note.follow(); }
    }

    Icon {
        x: 14
        y: 13
        name: "warning"
        size: 18
        colour: Theme.caution
    }
    Column {
        id: words

        x: 44
        y: 12
        width: parent.width - x - 14
        spacing: 2

        UiText {
            width: parent.width
            role: "rowLabel"
            size: 14
            wrapMode: Text.Wrap
            text: note.missing ? note.missing.title || "" : ""
        }
        UiText {
            width: parent.width
            role: "hint"
            size: 13
            color: Theme.fog
            wrapMode: Text.Wrap
            text: note.missing ? note.missing.text || "" : ""
        }
        UiText {
            width: parent.width
            visible: note.going.state === "failed"
            role: "hint"
            size: 13
            color: Theme.caution
            wrapMode: Text.Wrap
            text: note.going.error || ""
        }
        Item {
            width: parent.width
            height: note.packages.length > 0 ? fetch.height + 10 : 0
            visible: note.packages.length > 0

            Row {
                y: 10
                width: parent.width
                spacing: 12

                Button {
                    id: fetch

                    objectName: "careerDownload"
                    variant: note.busy ? "ghost" : "primary"
                    size: "sm"
                    icon: note.busy ? "" : "download"
                    text: note.busy ? "Cancel"
                        : (note.going.state === "failed" ? "Try again" : "Download") + ", " + (note.missing.size || "")
                    onClicked: note.busy ? note.careers.cancelDownload(note.packages) : note.careers.download(note.packages)
                }
                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    width: Math.max(0, parent.width - fetch.width - status.width - 24)
                    height: 4
                    radius: 2
                    visible: note.busy
                    color: Theme.white(0.12)

                    Rectangle {
                        width: parent.width * Math.max(0, Math.min(1, note.going.progress || 0))
                        height: parent.height
                        radius: 2
                        color: Theme.volt
                    }
                }
                UiText {
                    id: status

                    anchors.verticalCenter: parent.verticalCenter
                    visible: note.busy
                    role: "hint"
                    text: note.going.state === "queued" ? "Waiting"
                        : note.going.state === "checking" ? "Checking"
                        : Math.floor((note.going.progress || 0) * 100) + " %"
                }
            }
        }
    }
}
