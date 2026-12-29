import QtQuick
import LibreCorsa.Native

// One entry of a menu rail (the web's RailRow in menu-shell.tsx): icon, label and an optional line under it; the
// cursor fills it volt. `lg` (the title screen's modes), `md` (its setup grid, the slim rail beside a panel) and `sm`
// (the links under the grid, as wide as their label). `alignTop` keeps the label on the same line whether or not a detail
// follows, as the title screen's rows do; `chosen` is the entry whose panel is open; `link` adds the new-window mark.
Item {
    id: row

    property string label
    property string detail
    property string icon
    property string size: "md"
    property bool chosen: false
    /// "chalk", or "slate" for a quiet list
    property string tone: "chalk"
    property bool alignTop: false
    property bool link: false
    /// Said in a pill after the label
    property string badge

    signal clicked

    function press() {
        UiSounds.cue("confirm", row);
        clicked();
    }

    readonly property var sizes: ({
            lg: { minHeight: 60, gap: 16, radius: Theme.tileRadius, padX: 16, padY: 6, padTop: 8, icon: 24, labelRole: "disp", labelSize: 24, labelLine: 1 },
            md: { minHeight: 48, gap: 12, radius: Theme.rowRadius, padX: 14, padY: 4, padTop: 4, icon: 20, labelRole: "title", labelSize: 16, labelLine: 1.25 },
            sm: { minHeight: 44, gap: 8, radius: 22, padX: 12, padY: 0, padTop: 0, icon: 16, labelRole: "rowLabel", labelSize: 13, labelLine: 1.5 }
        })
    readonly property var metrics: sizes[size] || sizes.md
    readonly property bool cursor: activeFocus
    readonly property real labelLine: metrics.labelSize * metrics.labelLine
    readonly property color ink: cursor ? Theme.void_ : chosen || mouse.containsMouse || tone === "chalk" ? Theme.chalk : Theme.slate

    implicitWidth: metrics.padX + iconBox.width + metrics.gap + words.wordsWidth + (badge !== "" ? pill.width + metrics.gap : 0) + (link ? metrics.gap + 14 : 0) + metrics.padX
    implicitHeight: Math.max(metrics.minHeight, (top ? metrics.padTop : metrics.padY) + words.height + metrics.padY)
    activeFocusOnTab: true
    scale: mouse.pressed ? 0.985 : 1

    Behavior on scale {
        NumberAnimation {
            duration: Theme.stateMs
            easing.type: Easing.BezierSpline
            easing.bezierCurve: Theme.ease
        }
    }

    Keys.onReturnPressed: press()
    Keys.onEnterPressed: press()
    Keys.onSpacePressed: press()

    PillFace {
        chosen: row.chosen
        cursor: row.cursor
        hovered: mouse.containsMouse
        pressed: mouse.pressed
        radius: row.size === "sm" ? row.height / 2 : row.metrics.radius
    }

    // The icon, centred on the label's first line when the row is top-aligned
    Item {
        id: iconBox

        x: row.metrics.padX
        y: row.alignTop ? row.metrics.padTop : (row.height - height) / 2
        width: row.metrics.icon
        height: row.alignTop ? row.labelLine : row.metrics.icon

        Icon {
            anchors.centerIn: parent
            name: row.icon
            size: row.metrics.icon
            colour: row.cursor ? Theme.void_ : row.chosen ? Theme.chalk : mouse.containsMouse ? Theme.fog : Theme.slate
        }
    }

    Column {
        id: words

        x: iconBox.x + iconBox.width + row.metrics.gap
        y: row.alignTop ? row.metrics.padTop : (row.height - height) / 2
        width: (row.link ? linkMark.x - row.metrics.gap : row.width - row.metrics.padX) - x
        spacing: 2

        readonly property real wordsWidth: Math.max(labelText.implicitWidth, row.detail !== "" ? detailText.implicitWidth : 0)

        UiText {
            id: labelText

            width: parent.width
            role: row.metrics.labelRole
            size: row.metrics.labelSize
            weight: row.size === "sm" ? 600 : 700
            lineHeightFactor: row.metrics.labelLine
            elide: Text.ElideRight
            color: row.ink
            text: row.label
        }
        UiText {
            id: detailText

            width: parent.width
            visible: row.detail !== ""
            role: "hint"
            lineHeightFactor: 1.375
            wrapMode: Text.Wrap
            maximumLineCount: 2
            color: row.cursor ? Theme.alpha(Theme.void_, 0.75) : Theme.slate
            text: row.detail
        }
    }

    Badge {
        id: pill

        x: row.width - row.metrics.padX - width
        anchors.verticalCenter: parent.verticalCenter
        visible: row.badge !== ""
        text: row.badge
        size: "sm"
        variant: row.cursor ? "solid" : "soft"
    }

    Icon {
        id: linkMark

        x: row.width - row.metrics.padX - width
        anchors.verticalCenter: parent.verticalCenter
        visible: row.link
        name: "externalLink"
        size: 14
        colour: row.cursor ? Theme.void_ : Theme.slate
    }

    MouseArea {
        id: mouse

        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: row.press()
    }
}
