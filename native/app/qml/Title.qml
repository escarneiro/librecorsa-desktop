pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import QtQuick.Shapes
import LibreCorsa.Native
import "ui"

// The title screen over the live scene (the web's TitleMenu without a panel open): the logo and the input in use at
// the top; bottom left the rail with what the port has (Drive, the circuit and the car, Settings, Credits and Quit);
// bottom right what Drive starts, "up next"; the prompts and links out along the bottom. The car stands on the grid
// behind, turning slowly, framed right of the rail (SceneControls::frameTitle). Start on a pad drives too.
FocusScope {
    id: title

    required property QtObject scene
    /// titleContent (title_content.hpp): circuit and car
    property var content: ({})
    /// No settings were kept yet: Drive says it is the quick setup, as the web's first visit does
    property bool firstRun: false

    /// An entry that has no screen in the port yet
    signal notYet(string what)

    readonly property var circuit: content.circuit || ({})
    readonly property var car: content.car || ({})
    readonly property bool wide: width >= 1024
    readonly property real padX: width >= 640 ? 40 : 20
    readonly property real padTop: Math.min(40, Math.max(24, height * 0.036))
    readonly property real padBottom: 20
    readonly property real gap: Math.min(32, Math.max(20, height * 0.03))
    readonly property real railWidth: Math.min(width >= 1280 ? 500 : 460, width - 2 * padX)
    readonly property string speedUnit: scene ? scene.speedUnit : "kmh"

    readonly property var classNames: ({ f1: "Open-wheel", gt3: "GT3", proto: "Proto", classic: "Classic", road: "Road" })
    readonly property var classColours: ({ f1: "pink", gt3: "cyan", proto: "purple", classic: "lemon", road: "amber" })
    readonly property var qualityBadges: ({ original: ["Original", "info"], sim: ["Sim grade", "good"], sketchfab: ["Scan", "warn"], mod: ["Mod", "neutral"] })

    /// "1.80 km", or in miles
    function lengthText(metres) {
        const km = metres / 1000;
        return speedUnit === "mph" ? (km / 1.609344).toFixed(2) + "\u00a0mi" : km.toFixed(2) + "\u00a0km";
    }

    /// Where the car is framed: right of the rail, from 24 px past it (the web's clear area)
    function frame() {
        if (!scene || !visible)
            return;
        if (!wide) {
            scene.frameTitle(0, 1);
            return;
        }
        const from = Math.min(width - 120, padX + railWidth + 24);
        scene.frameTitle((from + (width - from) / 2) / width - 0.5, (width - from) / width);
    }

    onWidthChanged: frame()
    onVisibleChanged: {
        frame();
        if (visible)
            drive.forceActiveFocus();
    }
    Component.onCompleted: {
        frame();
        if (visible)
            drive.forceActiveFocus();
    }

    // The scene's left side darkened under the menu: void 97 % → 80 % at 35 % → clear at 70 % (all dimmed when narrow)
    Rectangle {
        anchors.fill: parent
        visible: title.wide
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0; color: Theme.alpha(Theme.void_, 0.97) }
            GradientStop { position: 0.35; color: Theme.alpha(Theme.void_, 0.80) }
            GradientStop { position: 0.70; color: "transparent" }
        }
    }
    Rectangle {
        anchors.fill: parent
        visible: !title.wide
        color: Theme.alpha(Theme.void_, 0.8)
    }

    FocusNav {
        id: nav

        root: title
        enabled: title.activeFocus
        autoFocus: false
        onStart: title.scene.drive()
    }

    // The logo, and the input in use
    Item {
        id: header

        x: title.padX
        y: title.padTop
        width: title.width - 2 * title.padX
        height: logo.height

        Logo {
            id: logo

            size: "md"
        }
        Row {
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            spacing: 8

            Icon {
                anchors.verticalCenter: parent.verticalCenter
                name: Navigation.mode === "pad" ? "controller" : "keyboard"
                size: 16
                colour: Theme.fog
            }
            UiText {
                anchors.verticalCenter: parent.verticalCenter
                role: "rowLabel"
                size: 13
                lineHeightFactor: 1.5
                color: Theme.fog
                text: Navigation.mode === "pad" ? "Controller" : "Keyboard"
            }
        }
    }

    // What the menu has, bottom left
    Column {
        id: rail

        x: title.padX
        y: footer.y - title.gap - height
        width: title.railWidth
        spacing: 20
        Nav.zone: "rail"

        HeroAction {
            id: drive

            objectName: "driveAction"
            width: parent.width
            label: "Drive"
            detail: title.firstRun ? "Quick setup" : ""
            focus: true
            Nav.entry: true
            onClicked: title.scene.drive()
        }

        Column {
            width: parent.width
            spacing: 12

            Grid {
                id: grid

                width: parent.width
                columns: 2
                columnSpacing: 4
                rowSpacing: 4

                readonly property real cell: (width - columnSpacing) / 2

                RailRow {
                    width: grid.cell
                    size: "md"
                    alignTop: true
                    icon: "circuit"
                    label: "Circuit"
                    detail: (title.circuit.name || "") + " · " + title.lengthText(title.circuit.lengthM || 0)
                    onClicked: title.notYet("Circuit")
                }
                RailRow {
                    width: grid.cell
                    size: "md"
                    alignTop: true
                    icon: "garage"
                    label: "Garage"
                    detail: (title.car.title || "") + (title.car.tyres ? " · " + title.car.tyres : "")
                    onClicked: title.notYet("Garage")
                }
                RailRow {
                    id: settingsRow

                    width: grid.cell
                    size: "md"
                    alignTop: true
                    icon: "settings"
                    label: "Settings"
                    onClicked: title.notYet("Settings")
                }
            }

            // The links under the grid, below a hairline
            Item {
                width: parent.width
                height: links.height

                Rectangle {
                    width: parent.width
                    height: 1
                    color: Theme.line
                }
                Flow {
                    id: links

                    width: parent.width
                    spacing: 2
                    topPadding: 11

                    RailRow {
                        size: "sm"
                        icon: "credits"
                        label: "Credits"
                        onClicked: title.notYet("Credits")
                    }
                    RailRow {
                        size: "sm"
                        icon: "leave"
                        label: "Quit"
                        onClicked: title.scene.quit()
                    }
                }
            }
        }
    }

    // Up next: what Drive starts
    Sheet {
        id: upNext

        x: title.width - title.padX - width
        y: footer.y - title.gap - height
        width: Math.min(380, title.width - 2 * title.padX)
        visible: title.wide && title.height >= 560

        Column {
            width: parent.width
            spacing: 16

            Row {
                width: parent.width
                spacing: 16

                TrackOutline {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 104
                    height: 84
                    map: title.circuit.outline || ({})
                }
                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 104 - 16
                    spacing: 4

                    UiText {
                        width: parent.width
                        role: "h3"
                        wrapMode: Text.Wrap
                        maximumLineCount: 3
                        text: title.circuit.name || ""
                    }
                    UiText {
                        width: parent.width
                        role: "hint"
                        wrapMode: Text.Wrap
                        maximumLineCount: 2
                        text: [title.circuit.layout, title.circuit.city].filter(Boolean).join(" · ")
                    }
                    Row {
                        UiText {
                            role: "hint"
                            font.family: Theme.mono
                            color: Theme.fog
                            text: title.lengthText(title.circuit.lengthM || 0)
                        }
                        UiText {
                            role: "hint"
                            text: " · "
                        }
                        UiText {
                            role: "hint"
                            font.family: Theme.mono
                            color: Theme.fog
                            text: String(title.circuit.turns || 0)
                        }
                        UiText {
                            role: "hint"
                            text: (title.circuit.turns === 1 ? " turn" : " turns")
                        }
                    }
                    Item {
                        width: 1
                        height: 4
                        visible: quality.visible
                    }
                    Badge {
                        id: quality

                        readonly property var look: title.qualityBadges[title.circuit.quality || ""]

                        visible: look !== undefined
                        text: look ? look[0] : ""
                        tone: look ? look[1] : "neutral"
                        size: "sm"
                        dot: "still"
                    }
                }
            }

            Rectangle {
                width: parent.width
                height: 1
                color: Theme.line
            }

            // Each cell at its laid-out height (a UiText's implicit height adds its top padding to its lines)
            GridLayout {
                width: parent.width
                columns: 2
                columnSpacing: 16
                rowSpacing: 10

                UiText {
                    Layout.preferredHeight: height
                    role: "hint"
                    text: "Car"
                }
                // The class tag, then the name right-aligned on up to two lines, both centred on the row
                Item {
                    Layout.preferredHeight: height
                    Layout.fillWidth: true
                    height: Math.max(carTitle.height, classTag.height)

                    UiText {
                        id: carTitle

                        x: parent.width - width
                        anchors.verticalCenter: parent.verticalCenter
                        width: Math.min(implicitWidth, parent.width - classTag.width - 8)
                        role: "rowLabel"
                        size: 14
                        lineHeightFactor: 1.5
                        horizontalAlignment: Text.AlignRight
                        wrapMode: Text.Wrap
                        maximumLineCount: 2
                        text: title.car.title || ""
                    }
                    Badge {
                        id: classTag

                        x: carTitle.x - 8 - width
                        anchors.verticalCenter: parent.verticalCenter
                        text: title.classNames[title.car.classId] || "Road"
                        colour: title.classColours[title.car.classId] || "amber"
                        size: "sm"
                    }
                }

                UiText {
                    Layout.preferredHeight: height
                    visible: livery.visible
                    role: "hint"
                    text: "Livery"
                }
                Row {
                    Layout.preferredHeight: height
                    id: livery

                    Layout.fillWidth: true
                    Layout.alignment: Qt.AlignRight | Qt.AlignVCenter
                    layoutDirection: Qt.RightToLeft
                    visible: (title.car.livery || "") !== ""
                    spacing: 8

                    UiText {
                        anchors.verticalCenter: parent.verticalCenter
                        role: "rowLabel"
                        size: 14
                        lineHeightFactor: 1.5
                        text: title.car.livery || ""
                    }
                    Swatch {
                        anchors.verticalCenter: parent.verticalCenter
                        colours: title.car.swatch || []
                    }
                }

                UiText {
                    Layout.preferredHeight: height
                    role: "hint"
                    text: "Assists"
                }
                UiText {
                    Layout.preferredHeight: height
                    Layout.fillWidth: true
                    role: "rowLabel"
                    size: 14
                    lineHeightFactor: 1.5
                    horizontalAlignment: Text.AlignRight
                    text: "TC + ABS"
                }

                UiText {
                    Layout.preferredHeight: height
                    role: "hint"
                    text: "HUD"
                }
                UiText {
                    Layout.preferredHeight: height
                    Layout.fillWidth: true
                    role: "rowLabel"
                    size: 14
                    lineHeightFactor: 1.5
                    horizontalAlignment: Text.AlignRight
                    text: "Blade"
                }

                UiText {
                    Layout.preferredHeight: height
                    role: "hint"
                    text: "Personal best"
                }
                UiText {
                    Layout.preferredHeight: height
                    readonly property string best: title.scene && title.scene.hud ? title.scene.hud.best : ""
                    readonly property bool none: !/[0-9]/.test(best)

                    Layout.fillWidth: true
                    role: none ? "rowLabel" : "data"
                    size: 14
                    weight: 600
                    lineHeightFactor: 1.5
                    horizontalAlignment: Text.AlignRight
                    color: none ? Theme.fog : Theme.chalk
                    text: none ? "No time yet" : best
                }
            }
        }
    }

    // The prompts on the left, the links out on the right
    Item {
        id: footer

        x: title.padX
        y: title.height - title.padBottom - height
        width: title.width - 2 * title.padX
        height: 13 + Math.max(prompts.height, outLinks.height)

        Rectangle {
            width: parent.width
            height: 1
            color: Theme.line
        }
        PromptBar {
            id: prompts

            y: 13
            width: parent.width - outLinks.width - 24
            rule: false
            prompts: {
                const list = [{ action: "move", label: "Move" }, { action: "select", label: "Select" }];
                if (Navigation.mode === "pad")
                    list.push({ action: "start", label: "Drive" });
                return list;
            }
        }
        Row {
            id: outLinks

            anchors.right: parent.right
            y: 13 + (Math.max(prompts.height, height) - height) / 2
            spacing: 20

            Repeater {
                model: [["LibreCorsa", "https://librecorsa.org"],
                        ["GitHub", "https://github.com/escarneiro/librecorsa-desktop"]]

                delegate: UiText {
                    id: link

                    required property var modelData

                    role: "rowLabel"
                    size: 13
                    lineHeightFactor: 1.5
                    color: linkMouse.containsMouse ? Theme.chalk : Theme.slate
                    font.underline: true
                    text: modelData[0]

                    MouseArea {
                        id: linkMouse

                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: Qt.openUrlExternally(link.modelData[1])
                    }
                }
            }
        }
    }

    // A livery's swatch: its colours in hard bands across a pill (the web's carSkinSwatchBackground)
    component Swatch: Shape {
        id: swatch

        property var colours: []

        readonly property bool three: colours.length === 3
        /// CSS's gradient line for 130 or 135 degrees across a 28 by 12 box
        readonly property real angle: (three ? 130 : 135) * Math.PI / 180
        readonly property real half: (28 * Math.abs(Math.sin(angle)) + 12 * Math.abs(Math.cos(angle))) / 2

        width: 28
        height: 12
        preferredRendererType: Shape.CurveRenderer

        ShapePath {
            strokeColor: "transparent"
            fillGradient: LinearGradient {
                x1: 14 - Math.sin(swatch.angle) * swatch.half
                y1: 6 + Math.cos(swatch.angle) * swatch.half
                x2: 14 + Math.sin(swatch.angle) * swatch.half
                y2: 6 - Math.cos(swatch.angle) * swatch.half
                GradientStop { position: 0; color: swatch.colours[0] || Theme.chalk }
                GradientStop { position: swatch.three ? 0.52 : 0.6; color: swatch.colours[0] || Theme.chalk }
                GradientStop { position: swatch.three ? 0.52001 : 0.60001; color: (swatch.three ? swatch.colours[2] : swatch.colours[1]) || Theme.chalk }
                GradientStop { position: swatch.three ? 0.64 : 1; color: (swatch.three ? swatch.colours[2] : swatch.colours[1]) || Theme.chalk }
                GradientStop { position: swatch.three ? 0.64001 : 1; color: swatch.colours[1] || Theme.chalk }
                GradientStop { position: 1; color: swatch.colours[1] || Theme.chalk }
            }

            PathRectangle {
                width: 28
                height: 12
                radius: 6
            }
        }
    }
}
