import QtQuick
import LibreCorsa.Native
import QtQuick.Shapes

// A picture tile (the web's MediaTile): a picture frame over a title, a line or two and badges. Chosen is the white
// edge with a check, the cursor the volt edge and halo. Without `source` the frame shows the web kit's stand-in
// gradient, titanium to well.
Item {
    id: tile

    property string title
    property string meta
    /// A picture's URL; empty for the stand-in
    property url source
    /// Width over height of the frame: 16 / 9 ("video"), 2 ("wide"), 1 ("square")
    property real aspect: 16 / 9
    property bool chosen: false
    property bool disabled: false
    property bool forceCursor: false
    /// Badges under the text
    default property alias badges: badgeRow.data
    /// A line of one's own between the text and the badges
    property alias note: noteSlot.data
    /// Over the frame's top left corner: an "In use" badge
    property alias overlay: overlaySlot.data
    /// Drawn in the frame, over the stand-in: a picture of one's own (a car fitted in, a circuit's outline)
    property alias media: mediaSlot.data
    /// In the frame's top right corner: a button for the pointer (the browser's star)
    property alias action: actionSlot.data
    /// Lines the title may take before it is cut
    property int titleLines: 1

    signal selected
    /// A double click (the browser runs the card's main action)
    signal doubleClicked

    readonly property bool cursor: activeFocus || forceCursor
    /// Draws its own cursor ring, so a setting row around it doesn't
    readonly property bool ownRing: true
    /// The 1.5 px edge, as the browser draws it
    readonly property real edge: Theme.borderWidth(1.5, Screen.devicePixelRatio)
    readonly property real frameHeight: (width - 2 * edge) / aspect

    function choose() {
        UiSounds.cue(disabled ? "refuse" : "confirm", tile);
        if (!disabled)
            selected();
    }

    implicitHeight: edge + frameHeight + words.height + 24 + edge
    activeFocusOnTab: true
    Nav.chosen: tile.chosen
    opacity: disabled ? 0.4 : 1

    Keys.onReturnPressed: choose()
    Keys.onEnterPressed: choose()
    Keys.onSpacePressed: choose()

    Ring {
        partRadius: Theme.tileRadius
        thickness: Theme.haloWidth
        colour: Theme.halo
        visible: tile.cursor
    }
    Rectangle {
        anchors.fill: parent
        radius: Theme.tileRadius
        color: press.pressed && !tile.disabled ? Theme.white(0.02) : tile.chosen ? Theme.white(0.05) : press.containsMouse && !tile.disabled ? Theme.white(0.03) : "transparent"
    }

    // The frame: rounded at the top inside the edge
    Shape {
        x: tile.edge
        y: tile.edge
        width: tile.width - 2 * tile.edge
        height: tile.frameHeight
        preferredRendererType: Shape.CurveRenderer

        ShapePath {
            strokeColor: "transparent"
            fillGradient: LinearGradient {
                // CSS's "to bottom right": the far corners on the line, the other two at the middle
                readonly property real w: tile.width - 2 * tile.edge
                readonly property real h: tile.frameHeight
                readonly property real reach: w * h / Math.sqrt(w * w + h * h)
                readonly property real dx: h / Math.sqrt(w * w + h * h) * reach
                readonly property real dy: w / Math.sqrt(w * w + h * h) * reach

                x1: w / 2 - dx
                y1: h / 2 - dy
                x2: w / 2 + dx
                y2: h / 2 + dy

                GradientStop {
                    position: 0
                    color: Theme.titanium
                }
                GradientStop {
                    position: 1
                    color: Theme.well
                }
            }

            PathRectangle {
                width: tile.width - 2 * tile.edge
                height: tile.frameHeight
                topLeftRadius: Theme.tileRadius - tile.edge
                topRightRadius: Theme.tileRadius - tile.edge
            }
        }
    }
    Image {
        x: tile.edge
        y: tile.edge
        width: tile.width - 2 * tile.edge
        height: tile.frameHeight
        source: tile.source
        fillMode: Image.PreserveAspectCrop
        visible: tile.source.toString() !== ""
    }
    Item {
        id: mediaSlot

        x: tile.edge
        y: tile.edge
        width: tile.width - 2 * tile.edge
        height: tile.frameHeight
        clip: true
    }
    Item {
        id: actionSlot

        x: tile.width - tile.edge - 8 - width
        y: tile.edge + 8
        width: childrenRect.width
        height: childrenRect.height
        z: 1
    }
    Item {
        id: overlaySlot

        x: tile.edge + 8
        y: tile.edge + 8
        width: childrenRect.width
        height: childrenRect.height
    }

    Column {
        id: words

        x: tile.edge + 12
        y: tile.edge + tile.frameHeight + 12
        width: tile.width - 2 * tile.edge - 24
        spacing: 4

        Item {
            width: parent.width
            height: name.height

            UiText {
                id: name

                width: parent.width - (check.visible ? check.width + 8 : 0)
                role: "title"
                size: 17
                lineHeightFactor: 1.25
                elide: Text.ElideRight
                wrapMode: tile.titleLines > 1 ? Text.Wrap : Text.NoWrap
                maximumLineCount: tile.titleLines
                // A height of its lines would elide it to the one line it starts with: the lines it needs, uncut
                height: Math.min(tile.titleLines, Math.max(1, natural.lineCount)) * lineBox

                UiText {
                    id: natural

                    width: parent.width
                    visible: false
                    role: "title"
                    size: 17
                    lineHeightFactor: 1.25
                    wrapMode: Text.Wrap
                    text: tile.titleLines > 1 ? tile.title : ""
                }
                color: tile.chosen || tile.cursor || press.containsMouse ? Theme.chalk : Theme.fog
                text: tile.title
            }
            Icon {
                id: check

                anchors.right: parent.right
                y: 1
                name: "success"
                size: 16
                colour: Theme.chalk
                visible: tile.chosen
            }
        }
        UiText {
            width: parent.width
            role: "hint"
            text: tile.meta
            visible: text !== ""
            wrapMode: Text.Wrap
            maximumLineCount: 2
            elide: Text.ElideRight
        }
        Item {
            id: noteSlot

            width: parent.width
            height: childrenRect.height
            visible: height > 0
        }
        Flow {
            id: badgeRow

            width: parent.width
            topPadding: 4
            spacing: 4
            visible: children.length > 0
        }
    }

    // The edge over the frame: chosen white, the cursor volt
    Rectangle {
        anchors.fill: parent
        radius: Theme.tileRadius
        color: "transparent"
        border.width: tile.cursor ? tile.edge + 1 : tile.edge
        border.color: tile.cursor ? Theme.volt : tile.chosen ? Theme.alpha(Theme.chalk, 0.6) : press.containsMouse && !tile.disabled ? Theme.keyline : Theme.line
    }

    MouseArea {
        id: press

        anchors.fill: parent
        hoverEnabled: true
        cursorShape: tile.disabled ? Qt.ForbiddenCursor : Qt.PointingHandCursor
        onClicked: {
            tile.forceActiveFocus();
            tile.choose();
        }
        onDoubleClicked: {
            if (!tile.disabled)
                tile.doubleClicked();
        }
    }
}
