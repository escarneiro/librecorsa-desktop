import QtQuick
import LibreCorsa.Native

// The one row every setting uses (the web's SettingRow): label and hint on the left, the control on the right; the
// whole row takes the cursor ring when its control has the focus. It bleeds 8 px into its card's padding, so its label
// lines up with the card's title. A disabled row greys its control, says why in place of the hint, and stays reachable.
FocusScope {
    id: row

    property string label
    property string hint
    /// The value differs from the default: a cyan dot by the label, and a reset button when `resettable`
    property bool changed: false
    property bool resettable: false
    /// Spoken name of the reset button
    property string resetLabel: "Reset " + label
    property bool disabled: false
    /// Shown in place of the hint while disabled
    property string reason
    property bool forceCursor: false
    /// The control below the words, across the row
    property bool stacked: false
    default property alias control: slot.data

    signal reset

    /// Its control is a tile, which draws its own ring
    readonly property bool ownRing: {
        for (const child of slot.children)
            if (child.ownRing === true && child.activeFocus)
                return true;
        return false;
    }
    readonly property bool cursor: forceCursor || (activeFocus && Navigation.focusShown && !ownRing)
    readonly property string shownHint: disabled && reason !== "" ? reason : hint
    /// The pointer is over the row
    readonly property bool hovered: hover.hovered

    // A control in a row reads the row: greyed out with it, and without a cursor ring of its own
    function tell() {
        for (const child of slot.children) {
            if (child.disabled !== undefined)
                child.disabled = Qt.binding(() => row.disabled);
            if (child.inRow !== undefined)
                child.inRow = true;
        }
    }

    Nav.row: true
    x: -8
    width: parent ? parent.width + 16 : implicitWidth
    implicitHeight: stacked ? words.height + 8 + controls.height + 16 : Math.max(52, Math.max(words.height, controls.height) + 16)

    Component.onCompleted: tell()

    // The cursor: a 2 px volt outline 1 px out, and a volt tint
    Ring {
        partRadius: Theme.rowRadius
        offset: 1
        thickness: 2
        colour: Theme.volt
        visible: row.cursor
    }
    Rectangle {
        anchors.fill: parent
        radius: Theme.rowRadius
        color: row.cursor ? Theme.alpha(Theme.volt, 0.06) : hover.hovered ? Theme.white(0.04) : "transparent"

        Behavior on color {
            ColorAnimation {
                duration: Theme.moveMs
                easing.type: Easing.BezierSpline
                easing.bezierCurve: Theme.ease
            }
        }
    }
    HoverHandler {
        id: hover
    }

    Column {
        id: words

        x: 8
        y: row.stacked ? 8 : (parent.height - height) / 2
        width: parent.width - 16 - (row.stacked ? 0 : controls.width + 16)
        spacing: 2

        Row {
            spacing: 8

            UiText {
                width: Math.min(implicitWidth, words.width - (row.changed ? 14 : 0))
                wrapMode: Text.Wrap
                role: "rowLabel"
                color: row.disabled ? Theme.fog : Theme.chalk
                text: row.label
            }
            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                width: 6
                height: 6
                radius: 3
                color: Theme.cyan
                visible: row.changed
            }
        }
        UiText {
            width: parent.width
            role: "hint"
            color: row.disabled && row.reason !== "" ? Theme.fog : Theme.slate
            text: row.shownHint
            visible: text !== ""
            wrapMode: Text.Wrap
        }
    }

    Row {
        id: controls

        anchors.right: parent.right
        anchors.rightMargin: 8
        y: row.stacked ? words.y + words.height + 8 : (parent.height - height) / 2
        spacing: 8

        IconButton {
            anchors.verticalCenter: parent.verticalCenter
            size: "sm"
            icon: "reset"
            label: row.resetLabel
            visible: row.changed && row.resettable && !row.disabled
            // Tab reaches it; the arrows pass it, and Delete or X press it
            Nav.skip: true
            Nav.rowReset: true
            onClicked: row.reset()
        }
        Item {
            id: slot

            anchors.verticalCenter: parent.verticalCenter
            width: childrenRect.width
            height: childrenRect.height
        }
    }
}
