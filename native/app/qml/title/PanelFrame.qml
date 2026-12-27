import QtQuick
import QtQuick.Controls as Controls
import LibreCorsa.Native
import "../ui"

// The frosted sheet an open panel sits on (the web's PanelFrame in TitleMenu): its heading, a line under it where the
// panel is about one thing, and Close (Esc, or B on a pad; the cursor skips it, as B steps back anyway). The panel's
// own parts go below; past the room it has, they scroll inside the sheet.
Item {
    id: frame

    property string title
    property string subtitle
    /// How tall it may be
    property real room: 600
    default property alias content: body.data
    /// Pinned below what scrolls
    property Component footer: null

    signal close

    readonly property real padX: 28
    readonly property real padTop: 24
    readonly property real padBottom: 26
    readonly property real gap: 18
    readonly property bool pad: Navigation.mode === "pad"
    /// The height the panel's own parts have before the sheet scrolls
    readonly property real bodyRoom: room - padTop - head.height - gap - padBottom - footerRoom
    readonly property real footerRoom: pinned.item ? pinned.height + 12 : 0
    /// What `footer` made
    readonly property Item footerItem: pinned.item

    implicitHeight: Math.min(room, padTop + head.height + gap + body.childrenRect.height + footerRoom + padBottom)

    Sheet {
        anchors.fill: parent
        padding: 0
    }

    Item {
        id: head

        x: frame.padX
        y: frame.padTop
        width: frame.width - 2 * frame.padX
        height: words.height

        Column {
            id: words

            width: parent.width - close.width - 16
            spacing: 6

            // As tall as Close beside it, the heading centred in it
            Item {
                width: parent.width
                height: Math.max(36, heading.height)

                UiText {
                    id: heading

                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width
                    role: "h2"
                    wrapMode: Text.Wrap
                    text: frame.title
                }
            }
            UiText {
                width: parent.width
                visible: frame.subtitle !== ""
                role: "body"
                wrapMode: Text.Wrap
                text: frame.subtitle
            }
        }
        Button {
            id: close

            objectName: "panelClose"
            anchors.right: parent.right
            variant: "ghost"
            size: "sm"
            prompt: frame.pad ? "" : "Esc"
            padPrompt: "b"
            icon: frame.pad ? "" : "close"
            text: "Close"
            Nav.skip: true
            onClicked: frame.close()
        }
    }

    Flickable {
        id: scroller

        objectName: "panelScroller"
        y: head.y + head.height + frame.gap
        width: frame.width
        height: frame.height - y - frame.padBottom - frame.footerRoom
        contentHeight: body.childrenRect.height
        clip: contentHeight > height
        interactive: contentHeight > height
        boundsBehavior: Flickable.StopAtBounds
        Controls.ScrollBar.vertical: Controls.ScrollBar {
            policy: scroller.interactive ? Controls.ScrollBar.AsNeeded : Controls.ScrollBar.AlwaysOff
        }

        Item {
            id: body

            x: frame.padX
            width: frame.width - 2 * frame.padX
            height: childrenRect.height
        }
    }

    Loader {
        id: pinned

        x: frame.padX
        y: frame.height - frame.padBottom - height
        width: frame.width - 2 * frame.padX
        sourceComponent: frame.footer
    }
}
