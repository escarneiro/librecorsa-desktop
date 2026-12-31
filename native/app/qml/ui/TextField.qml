import QtQuick

// A 44 px field on a well with its label above (the web's TextField). The focus is the volt edge and halo; an error
// turns the edge crimson and says, under it, how to fix it. `rows` above 1 makes it a text area.
Column {
    id: field

    property string label
    property alias text: input.text
    property string placeholder
    property string hint
    property string error
    /// A 16 px icon before the text
    property string icon
    property bool disabled: false
    property bool forceCursor: false
    property int rows: 1
    property int maximumLength: 32767
    /// Shows dots: a password, or a code that isn't to be seen
    property bool secret: false
    /// To be read and copied only
    property bool readOnly: false
    /// Inside, at its right end: a button
    property alias trailing: tail.data

    /// Enter in a one-line field
    signal accepted

    readonly property bool multiline: rows > 1
    readonly property bool cursor: forceCursor || editor.activeFocus || input.activeFocus

    /// Puts the caret in it, its text selected (a search field jumped to)
    function takeFocus() {
        if (multiline) {
            editor.forceActiveFocus();
            editor.selectAll();
        } else {
            input.forceActiveFocus();
            input.selectAll();
        }
    }

    spacing: 6

    UiText {
        role: "fieldLabel"
        text: field.label
        visible: text !== ""
    }

    Item {
        width: field.width
        height: field.multiline ? field.rows * 22.5 + 22 : 44
        opacity: field.disabled ? 0.4 : 1

        Ring {
            partRadius: Theme.rowRadius
            thickness: Theme.haloWidth
            colour: Theme.halo
            visible: field.cursor
        }
        Rectangle {
            anchors.fill: parent
            radius: Theme.rowRadius
            color: Theme.well
            border.width: 1
            border.color: field.cursor ? Theme.volt : field.error !== "" ? Theme.loss : hover.hovered && !field.disabled ? Theme.keyline : Theme.line
        }
        HoverHandler {
            id: hover

            cursorShape: field.disabled ? Qt.ForbiddenCursor : Qt.IBeamCursor
        }

        Icon {
            id: icon

            x: 14
            anchors.verticalCenter: parent.verticalCenter
            name: field.icon
            size: 16
            colour: Theme.slate
            visible: field.icon !== "" && !field.multiline
        }
        TextInput {
            id: input

            onAccepted: field.accepted()
            x: icon.visible ? 14 + 16 + 10 : 14
            width: parent.width - x - (tail.children.length > 0 ? tail.width + 14 : 14)
            height: parent.height
            visible: !field.multiline
            echoMode: field.secret ? TextInput.Password : TextInput.Normal
            readOnly: field.readOnly
            enabled: !field.disabled
            // Tab and the menu cursor reach it, as a browser's field
            activeFocusOnTab: true
            verticalAlignment: TextInput.AlignVCenter
            font.family: Theme.sans
            font.pixelSize: 15
            font.weight: 500
            font.variableAxes: ({ "wght": 500 })
            color: Theme.chalk
            selectionColor: Theme.volt
            selectedTextColor: Theme.void_
            maximumLength: field.maximumLength
            clip: true

            UiText {
                anchors.verticalCenter: parent.verticalCenter
                role: "body"
                size: 15
                weight: 500
                color: Theme.slate
                text: field.placeholder
                visible: input.text === "" && !field.multiline
            }
        }
        Item {
            id: tail

            anchors.right: parent.right
            anchors.rightMargin: 6
            anchors.verticalCenter: parent.verticalCenter
            width: childrenRect.width
            height: childrenRect.height
        }
        TextEdit {
            id: editor

            x: 14
            y: 10
            width: parent.width - 28
            height: parent.height - 20
            visible: field.multiline
            enabled: !field.disabled
            activeFocusOnTab: true
            text: input.text
            onTextChanged: if (field.multiline) input.text = text
            wrapMode: TextEdit.Wrap
            font.family: Theme.sans
            font.pixelSize: 15
            font.weight: 500
            font.variableAxes: ({ "wght": 500 })
            color: Theme.chalk
            selectionColor: Theme.volt
            selectedTextColor: Theme.void_
            clip: true
        }
    }

    Row {
        spacing: 6
        visible: field.error !== ""

        Icon {
            y: 1
            name: "error"
            size: 14
            colour: Theme.loss
        }
        UiText {
            width: field.width - 20
            role: "body"
            size: 12
            weight: 500
            lineHeightFactor: 1.4
            color: Theme.loss
            text: field.error
            wrapMode: Text.Wrap
        }
    }
    UiText {
        width: field.width
        role: "hint"
        text: field.hint
        visible: text !== ""
        wrapMode: Text.Wrap
    }
}
