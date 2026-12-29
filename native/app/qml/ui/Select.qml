pragma ComponentBehavior: Bound

import QtQuick
import LibreCorsa.Native
import QtQuick.Controls.Basic as Controls

// A 40 px pill that opens a list (the web's Select), for more than five options or long ones. Enter, Space or Alt+Down
// opens it; in the list up and down move, Enter chooses, Esc closes. The list opens below, or above where there is
// more room there.
Item {
    id: select

    /// [{ id, label, detail, disabled }]
    property var options: []
    property string value
    property string placeholder: "Choose…"
    property bool disabled: false
    property bool inRow: false
    property bool forceCursor: false
    readonly property bool open: list.opened

    signal chosen(string id)

    readonly property var current: {
        for (const o of options)
            if (o.id === value)
                return o;
        return null;
    }
    readonly property bool cursor: activeFocus || forceCursor

    function show() {
        UiSounds.cue(disabled ? "refuse" : "confirm", select);
        if (!disabled)
            list.open();
    }

    implicitWidth: 192
    implicitHeight: 40
    activeFocusOnTab: true
    Nav.picker: true
    opacity: disabled ? 0.4 : 1
    scale: press.pressed && !disabled ? 0.985 : 1

    Keys.onReturnPressed: show()
    Keys.onEnterPressed: show()
    Keys.onSpacePressed: show()
    Keys.onDownPressed: event => {
        if (event.modifiers & Qt.AltModifier)
            show();
        else
            event.accepted = false;
    }

    Ring {
        partRadius: select.height / 2
        thickness: Theme.haloWidth
        colour: Theme.halo
        visible: select.cursor
    }
    Rectangle {
        anchors.fill: parent
        radius: height / 2
        color: select.cursor ? (press.pressed ? Theme.voltDim : Theme.volt)
             : press.pressed ? Theme.titanium
             : press.containsMouse || select.open ? Theme.line : Theme.titanium
        border.width: select.cursor ? 0 : 1
        border.color: press.containsMouse || select.open ? Theme.keyline : Theme.line

        Behavior on color {
            ColorAnimation {
                duration: Theme.stateMs
                easing.type: Easing.BezierSpline
                easing.bezierCurve: Theme.ease
            }
        }
    }
    UiText {
        x: 16
        anchors.verticalCenter: parent.verticalCenter
        width: parent.width - 16 - 12 - 8 - 16
        role: "body"
        size: 14
        weight: 600
        elide: Text.ElideRight
        color: select.cursor ? (select.current ? Theme.void_ : Theme.alpha(Theme.void_, 0.7)) : select.current ? Theme.chalk : Theme.slate
        text: select.current ? select.current.label : select.placeholder
    }
    Icon {
        anchors.right: parent.right
        anchors.rightMargin: 12
        anchors.verticalCenter: parent.verticalCenter
        name: "expand"
        size: 16
        colour: select.cursor ? Theme.void_ : Theme.chalk
        rotation: select.open ? 180 : 0

        Behavior on rotation {
            NumberAnimation {
                duration: Theme.moveMs
                easing.type: Easing.BezierSpline
                easing.bezierCurve: Theme.ease
            }
        }
    }
    MouseArea {
        id: press

        anchors.fill: parent
        hoverEnabled: true
        cursorShape: select.disabled ? Qt.ForbiddenCursor : Qt.PointingHandCursor
        onClicked: {
            select.forceActiveFocus();
            if (list.opened)
                list.close();
            else
                select.show();
        }
    }

    Controls.Popup {
        id: list

        // Where the pill is as the list opens: it may have moved since it was made
        property real below: 0
        property real above: 0
        readonly property bool up: below < 240 && above > below

        property int at: 0
        /// Closed by a choice, not by a step back
        property bool taken: false

        function moveTo(i) {
            if (i === at)
                return;
            at = i;
            UiSounds.cue("move", select);
        }

        width: Math.max(select.width, 224)
        height: Math.min(entries.contentHeight + 12 + 2, 360, (up ? above : below) - 6)
        y: up ? -height - 6 : select.height + 6
        padding: 0
        modal: false
        focus: true
        closePolicy: Controls.Popup.CloseOnEscape | Controls.Popup.CloseOnPressOutsideParent

        onAboutToShow: {
            taken = false;
            below = (Controls.Overlay.overlay ? Controls.Overlay.overlay.height : 0) - select.mapToItem(null, 0, select.height).y - 12;
            above = select.mapToItem(null, 0, 0).y - 12;
            at = Math.max(0, select.options.findIndex(o => o.id === select.value));
            entries.positionViewAtIndex(at, ListView.Contain);
        }
        onClosed: {
            if (!taken)
                UiSounds.cue("back", select);
            select.forceActiveFocus();
        }

        enter: Transition {}
        exit: Transition {}

        background: Item {
            BoxShadow {
                anchors.fill: parent
                radius: Theme.tileRadius
                offsetX: Theme.popShadow.x
                offsetY: Theme.popShadow.y
                blur: Theme.popShadow.blur
                colour: Theme.popShadow.colour
            }
            Rectangle {
                anchors.fill: parent
                radius: Theme.tileRadius
                color: Theme.carbon
                border.width: 1
                border.color: Theme.white(0.07)
            }
        }

        contentItem: ListView {
            id: entries

            anchors.fill: parent
            anchors.margins: 7
            clip: true
            spacing: 2
            model: select.options
            currentIndex: list.at
            boundsBehavior: Flickable.StopAtBounds
            focus: true

            Keys.onUpPressed: list.moveTo(Math.max(0, list.at - 1))
            Keys.onDownPressed: list.moveTo(Math.min(select.options.length - 1, list.at + 1))
            Keys.onReturnPressed: entries.choose(list.at)
            Keys.onEnterPressed: entries.choose(list.at)
            Keys.onSpacePressed: entries.choose(list.at)
            Keys.onTabPressed: list.close()

            function choose(i) {
                const o = select.options[i];
                if (o)
                    UiSounds.cue(o.disabled ? "refuse" : "confirm", select);
                if (!o || o.disabled)
                    return;
                list.taken = true;
                if (o.id !== select.value)
                    select.chosen(o.id);
                list.close();
            }

            delegate: Item {
                id: entry

                required property var modelData
                required property int index

                width: ListView.view.width
                height: Math.max(40, words.height + 16)
                opacity: modelData.disabled ? 0.4 : 1

                PillFace {
                    id: face

                    radius: Theme.nubRadius
                    restInk: Theme.fog
                    chosen: entry.modelData.id === select.value
                    cursor: entry.index === list.at
                    hovered: hover.containsMouse
                    pressed: hover.pressed
                }
                Column {
                    id: words

                    x: 12
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 24 - (check.visible ? 16 + 12 : 0)

                    UiText {
                        width: parent.width
                        role: "body"
                        size: 14
                        weight: 600
                        elide: Text.ElideRight
                        color: face.ink
                        text: entry.modelData.label
                    }
                    UiText {
                        width: parent.width
                        role: "body"
                        size: 12
                        lineHeightFactor: 1.375
                        elide: Text.ElideRight
                        color: face.cursor ? Theme.alpha(Theme.void_, 0.7) : Theme.slate
                        text: entry.modelData.detail || ""
                        visible: text !== ""
                    }
                }
                Icon {
                    id: check

                    anchors.right: parent.right
                    anchors.rightMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    name: "check"
                    size: 16
                    colour: face.ink
                    visible: face.chosen
                }
                MouseArea {
                    id: hover

                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: entry.modelData.disabled ? Qt.ForbiddenCursor : Qt.PointingHandCursor
                    onEntered: list.at = entry.index
                    onClicked: entries.choose(entry.index)
                }
            }
        }
    }
}
