import QtQuick
import LibreCorsa.Native
import "../ui"

// A car's liveries to pick from (the web's CarSkinPicker): a swatch each, the worn one in a white ring, the cursor in
// the volt one, and the name below of the one pointed at or focused, else the worn one's. Pointing or focusing only
// previews (`previewPicture`); a click, Enter or A puts it on.
Column {
    id: picker

    /// The car they are for
    property string carId
    /// [{id, name, swatch, picture}]
    property var skins: []
    /// The worn one's id
    property string value
    /// The surface behind, which shows between a swatch and its ring
    property color gap: Theme.void_
    /// The one pointed at or focused, or empty
    property string preview: ""
    readonly property string previewPicture: (skins.find(s => s.id === preview) || {}).picture || ""
    readonly property var shown: skins.find(s => s.id === (preview || value)) || ({})

    signal chosen(string id)

    onCarIdChanged: preview = ""
    onVisibleChanged: if (!visible) preview = ""

    spacing: 8

    Flow {
        id: swatches

        width: parent.width
        spacing: 8

        HoverHandler {
            onHoveredChanged: if (!hovered) picker.preview = ""
        }

        Repeater {
            // Counted, not listed: a new list of the same liveries keeps the swatches, and the focus on one
            model: picker.skins.length

            delegate: Item {
                id: pill

                required property int index
                readonly property var skin: picker.skins[index] || ({})
                readonly property bool worn: skin.id === picker.value

                function choose() {
                    if (!pill.worn)
                        UiSounds.cue("confirm", pill);
                    picker.chosen(skin.id);
                }

                objectName: "livery" + index
                width: 56
                height: 36
                activeFocusOnTab: true
                Nav.chosen: pill.worn
                Accessible.role: Accessible.RadioButton
                Accessible.name: pill.skin.name || ""
                Accessible.checked: pill.worn
                onActiveFocusChanged: {
                    if (activeFocus)
                        picker.preview = skin.id;
                    else if (picker.preview === skin.id)
                        picker.preview = "";
                }

                Keys.onReturnPressed: choose()
                Keys.onEnterPressed: choose()
                Keys.onSpacePressed: choose()

                // The cursor's halo, then the ring 2 px out, of the cursor or of the worn one
                Ring {
                    partRadius: pill.height / 2
                    offset: 4
                    thickness: 5
                    colour: Theme.alpha(Theme.volt, 0.14)
                    visible: pill.activeFocus
                }
                Rectangle {
                    anchors.fill: parent
                    anchors.margins: -2
                    radius: height / 2
                    color: picker.gap
                    visible: pill.activeFocus || pill.worn
                }
                Ring {
                    partRadius: pill.height / 2
                    offset: pill.activeFocus || pill.worn ? 2 : 0
                    thickness: pill.activeFocus || pill.worn ? 2 : 1
                    colour: pill.activeFocus ? Theme.volt : pill.worn ? Theme.chalk : Theme.slate
                    visible: pill.activeFocus || pill.worn || mouse.containsMouse
                }
                Swatch {
                    width: pill.width
                    height: pill.height
                    colours: pill.skin.swatch || []
                }
                // The light on its upper half
                Item {
                    width: parent.width
                    height: parent.height / 2
                    clip: true

                    Rectangle {
                        width: pill.width
                        height: pill.height
                        radius: height / 2
                        gradient: Gradient {
                            GradientStop { position: 0; color: Theme.white(0.25) }
                            GradientStop { position: 0.5; color: Theme.white(0) }
                        }
                    }
                }
                Rectangle {
                    anchors.fill: parent
                    radius: height / 2
                    color: "transparent"
                    border.width: 1
                    border.color: Theme.white(0.15)
                    visible: !pill.worn
                }
                MouseArea {
                    id: mouse

                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onEntered: picker.preview = pill.skin.id
                    onClicked: {
                        pill.forceActiveFocus();
                        picker.preview = pill.skin.id;
                        pill.choose();
                    }
                }
            }
        }
    }
    UiText {
        objectName: "liveryName"
        width: parent.width
        role: "body"
        size: 13
        weight: 600
        color: Theme.fog
        elide: Text.ElideRight
        text: picker.shown.name || ""
    }
}
