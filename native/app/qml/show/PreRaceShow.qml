pragma ComponentBehavior: Bound

import QtQuick
import LibreCorsa.Native
import "../ui"

// The show before a career's round: a title, the circuit drawn, the flight over it, the tyres, who takes part or the
// grid, and the start's card, which waits (the web's `PreRaceShow.tsx`)
Item {
    id: page

    /// The ShowModel
    required property QtObject show
    readonly property bool closed: ["title", "circuit"].includes(show.scene)
    /// It is laid out for a window of at least this size, and made smaller for one that isn't
    readonly property real fit: Math.min(1, width / 1240, height / 680)

    component Blade: Rectangle {
        color: Theme.volt
        antialiasing: true
        transform: Matrix4x4 {
            matrix: Qt.matrix4x4(1, -0.25, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1)
        }
    }
    component Heading: Item {
        id: heading

        property string text
        property string side

        width: parent?.width ?? 0
        height: 58

        Blade {
            x: 24
            anchors.verticalCenter: parent.verticalCenter
            width: 6
            height: 24
        }
        UiText {
            x: 40
            anchors.verticalCenter: parent.verticalCenter
            role: "disp"
            size: 32
            lineHeightFactor: 1
            text: heading.text
        }
        UiText {
            anchors.right: parent.right
            anchors.rightMargin: 20
            anchors.verticalCenter: parent.verticalCenter
            role: "mono"
            size: 12
            weight: 700
            color: Theme.fog
            text: heading.side
        }
        Rectangle {
            anchors.bottom: parent.bottom
            width: parent.width
            height: 1
            color: Theme.line
        }
    }
    /// Facts in cells, side by side
    component Specs: Grid {
        id: specs

        property var facts: []
        /// So many of the first are in volt
        property int lit: 0
        property int after: 450

        width: parent?.width ?? 0

        Repeater {
            model: specs.facts

            ShowItem {
                id: spec

                required property string modelData
                required property int index

                width: specs.width / specs.columns
                // The row is as high as its longest fact
                height: Math.max(46, words.implicitHeight + 24)
                after: specs.after + index * 160

                Rectangle {
                    anchors.right: parent.right
                    width: 1
                    height: parent.height
                    color: Theme.alpha(Theme.line, 0.7)
                }
                Rectangle {
                    anchors.bottom: parent.bottom
                    width: parent.width
                    height: 1
                    color: Theme.alpha(Theme.line, 0.7)
                }
                UiText {
                    id: words

                    objectName: "showSpec"
                    x: 16
                    width: parent.width - 24
                    anchors.verticalCenter: parent.verticalCenter
                    role: "mono"
                    size: 15
                    weight: 700
                    tracking: 0.02
                    wrapMode: Text.WordWrap
                    color: spec.index < specs.lit ? Theme.volt : Theme.chalk
                    text: spec.modelData
                }
            }
        }
    }

    // Nothing under it takes the pointer
    MouseArea {
        anchors.fill: parent
        hoverEnabled: true
        acceptedButtons: Qt.AllButtons
    }

    // The opening has a ground of its own, with the circuit on it; the rest lies over the picture
    Rectangle {
        anchors.fill: parent
        visible: !page.closed
        gradient: Gradient {
            GradientStop { position: 0; color: Theme.alpha(Theme.void_, 0.5) }
            GradientStop { position: 0.45; color: Theme.alpha(Theme.void_, 0) }
            GradientStop { position: 1; color: Theme.alpha(Theme.void_, 0.84) }
        }
    }
    Rectangle {
        anchors.fill: parent
        visible: page.closed
        gradient: Gradient {
            GradientStop { position: 0; color: Theme.void_ }
            GradientStop { position: 0.42; color: Theme.carbon }
            GradientStop { position: 1; color: Theme.void_ }
        }

        Print {
            anchors.fill: parent
            opacity: 0.75
        }
        CircuitStageItem {
            objectName: "circuitStage"
            anchors.fill: parent
            model: page.show
            detail: Screen.devicePixelRatio
        }
    }

    // One for each scene, made anew so that what comes in does
    Repeater {
        model: page.show.scene !== "" ? [{ number: page.show.number, scene: page.show.scene, before: page.show.before, length: page.show.length }] : []

        Item {
            id: scene

            required property var modelData
            /// Only this scene's: the next one's comes with an item of its own
            property var card: page.show.card

            objectName: "showScene"
            width: page.width / page.fit
            height: page.height / page.fit
            scale: page.fit
            transformOrigin: Item.TopLeft
            Component.onCompleted: scene.card = page.show.card

            Connections {
                target: page.show

                function onSceneChanged() {
                    if (page.show.number === scene.modelData.number)
                        scene.card = page.show.card;
                }
            }

            Loader {
                x: 40
                y: 24
                width: parent.width - 80
                height: parent.height - 24 - 72
                sourceComponent: ({ title: titleCard, circuit: circuitCard, aerial: aerialCards, tyres: tyreCards,
                                    gridIntro: gridIntro, gridPair: gridPair, field: fieldCard, car: carCard,
                                    ready: readyCard })[scene.modelData.scene]
            }

            Component {
                id: titleCard

                Item {
                    Item {
                        anchors.bottom: parent.bottom
                        anchors.bottomMargin: 27
                        width: Math.min(920, parent.width)
                        height: words.height + 20

                        CardEdge {
                            anchors.fill: parent
                        }
                        Column {
                            id: words

                            y: 20
                            width: parent.width - 32
                            spacing: 16

                            Item {
                                width: parent.width
                                height: title.height

                                Blade {
                                    id: blade

                                    property real shown: 0

                                    x: 24
                                    width: 14
                                    height: parent.height * shown
                                    anchors.bottom: parent.bottom

                                    Entrance {
                                        of: blade
                                        lasts: 540
                                    }
                                }
                                ShowItem {
                                    id: title

                                    x: 56
                                    width: parent.width - 56
                                    height: name.height
                                    enters: "title"

                                    UiText {
                                        id: name

                                        objectName: "showTitle"
                                        width: parent.width
                                        role: "disp"
                                        size: 82
                                        lineHeightFactor: 0.92
                                        wrapMode: Text.WordWrap
                                        maximumLineCount: 2
                                        elide: Text.ElideRight
                                        text: scene.card.heading ?? ""
                                    }
                                }
                            }
                            Row {
                                ShowItem {
                                    enters: "wipe"
                                    after: 200
                                    width: ribbon.implicitWidth + 32
                                    height: 36

                                    Rectangle {
                                        anchors.fill: parent
                                        color: Theme.volt

                                        UiText {
                                            id: ribbon

                                            anchors.centerIn: parent
                                            role: "chipText"
                                            size: 14
                                            tracking: 0.06
                                            color: Theme.void_
                                            text: scene.card.ribbon ?? ""
                                        }
                                    }
                                }
                                ShowItem {
                                    visible: subtitle.text !== ""
                                    enters: "wipe"
                                    after: 320
                                    width: subtitle.implicitWidth + 32
                                    height: 36

                                    Rectangle {
                                        anchors.fill: parent
                                        color: Theme.alpha(Theme.carbon, 0.92)
                                        border.width: 1
                                        border.color: Theme.alpha(Theme.chalk, 0.14)

                                        UiText {
                                            id: subtitle

                                            anchors.centerIn: parent
                                            role: "rowLabel"
                                            size: 16
                                            text: scene.card.subtitle ?? ""
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }

            Component {
                id: circuitCard

                Item {
                    SceneBug {
                        title: scene.card.name ?? ""
                        accent: scene.card.round ?? ""
                    }
                    ShowItem {
                        anchors.bottom: parent.bottom
                        enters: "left"
                        after: 700
                        width: 500
                        height: facts.height

                        ShowSheet {
                            id: facts

                            width: parent.width

                            Column {
                                width: parent.width

                                Item {
                                    width: parent.width
                                    height: names.height + 24

                                    Column {
                                        id: names

                                        x: 20
                                        y: 12
                                        width: parent.width - 40
                                        spacing: 2

                                        UiText {
                                            width: parent.width
                                            role: "disp"
                                            size: 24
                                            lineHeightFactor: 1.25
                                            elide: Text.ElideRight
                                            text: scene.card.name ?? ""
                                        }
                                        UiText {
                                            visible: text !== ""
                                            role: "mono"
                                            size: 12
                                            weight: 700
                                            color: Theme.fog
                                            text: scene.card.place ?? ""
                                        }
                                    }
                                    Rectangle {
                                        anchors.bottom: parent.bottom
                                        width: parent.width
                                        height: 1
                                        color: Theme.line
                                    }
                                }
                                Specs {
                                    columns: 3
                                    facts: scene.card.specs ?? []
                                    lit: 2
                                    after: 1050
                                }
                            }
                        }
                    }
                }
            }

            Component {
                id: aerialCards

                Item {
                    SceneBug {
                        title: scene.card.name ?? ""
                        line: scene.card.place ?? ""
                    }
                    InfoBar {
                        // Above the table where there isn't room for both
                        readonly property bool beside: width + 388 <= parent.width || !table.visible

                        anchors.bottom: beside ? parent.bottom : table.top
                        anchors.bottomMargin: beside ? 0 : 10
                        after: 320
                        items: scene.card.items ?? []
                    }
                    ShowItem {
                        id: table

                        objectName: "showStandings"
                        visible: (scene.card.standings ?? []).length > 0
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        enters: "right"
                        after: scene.modelData.length * 0.4
                        width: 372
                        height: standings.height

                        ShowSheet {
                            id: standings

                            width: parent.width

                            Column {
                                width: parent.width

                                Item {
                                    width: parent.width
                                    height: 43

                                    UiText {
                                        x: 16
                                        anchors.verticalCenter: parent.verticalCenter
                                        role: "disp"
                                        size: 22
                                        lineHeightFactor: 1
                                        text: "Championship"
                                    }
                                    Blade {
                                        anchors.right: parent.right
                                        anchors.rightMargin: 16
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: 32
                                        height: 6
                                    }
                                }
                                Repeater {
                                    model: scene.card.standings ?? []

                                    Rectangle {
                                        id: row

                                        required property var modelData
                                        readonly property bool mine: modelData.player

                                        width: parent?.width ?? 0
                                        height: 37
                                        color: mine ? Theme.volt : "transparent"

                                        Rectangle {
                                            width: parent.width
                                            height: 1
                                            color: Theme.alpha(Theme.line, 0.6)
                                        }
                                        UiText {
                                            x: 14
                                            width: 24
                                            horizontalAlignment: Text.AlignHCenter
                                            anchors.verticalCenter: parent.verticalCenter
                                            role: "mono"
                                            size: 14
                                            weight: 800
                                            color: row.mine ? Theme.void_
                                                   : [Theme.podiumGold, Theme.podiumSilver, Theme.podiumBronze][row.modelData.place - 1] ?? Theme.fog
                                            text: row.modelData.place
                                        }
                                        Rectangle {
                                            x: 48
                                            anchors.verticalCenter: parent.verticalCenter
                                            width: 6
                                            height: 20
                                            color: row.modelData.colour
                                            border.width: row.mine ? 1 : 0
                                            border.color: Theme.alpha(Theme.void_, 0.5)
                                        }
                                        DriverName {
                                            x: 64
                                            width: points.x - x - 10
                                            anchors.verticalCenter: parent.verticalCenter
                                            who: row.modelData
                                            firstInk: row.mine ? Theme.alpha(Theme.void_, 0.85) : Theme.fog
                                            lastInk: row.mine ? Theme.void_ : Theme.chalk
                                        }
                                        Rectangle {
                                            id: points

                                            anchors.right: parent.right
                                            anchors.rightMargin: 14
                                            anchors.verticalCenter: parent.verticalCenter
                                            width: score.implicitWidth + 16
                                            height: 22
                                            radius: Theme.nubRadius
                                            color: row.mine ? Theme.alpha(Theme.void_, 0.15) : Theme.carbon

                                            UiText {
                                                id: score

                                                anchors.centerIn: parent
                                                role: "mono"
                                                size: 12
                                                weight: 800
                                                lineHeightFactor: 1
                                                color: row.mine ? Theme.void_ : Theme.chalk
                                                text: row.modelData.points
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }

            Component {
                id: tyreCards

                Item {
                    id: tyres

                    /// The camera goes into the wheel then
                    readonly property int dive: Math.max(0, scene.modelData.length - 1100)

                    Item {
                        id: dock

                        anchors.fill: parent

                        SequentialAnimation {
                            running: true

                            PauseAnimation {
                                duration: Math.max(0, tyres.dive - 140)
                            }
                            ParallelAnimation {
                                NumberAnimation { target: dock; property: "opacity"; to: 0; duration: 380; easing.type: Easing.InQuad }
                                NumberAnimation { target: down; property: "y"; to: 18; duration: 380; easing.type: Easing.InQuad }
                            }
                        }
                        transform: Translate {
                            id: down
                        }

                        ShowItem {
                            anchors.bottom: parent.bottom
                            enters: "wipe"
                            width: sheet.width
                            height: sheet.height

                            ShowSheet {
                                id: sheet

                                width: tiles.width + 3

                                Column {
                                    width: parent.width

                                    Heading {
                                        text: "Tyres"
                                        side: "Also available"
                                    }
                                    Row {
                                        id: tiles

                                        Repeater {
                                            model: (scene.card.dry ?? []).concat(scene.card.wet ?? [])

                                            ShowItem {
                                                id: tile

                                                required property var modelData
                                                required property int index
                                                readonly property bool small: index >= (scene.card.dry ?? []).length

                                                width: small ? 128 : 168
                                                height: 218
                                                after: 220 + index * 160

                                                Rectangle {
                                                    anchors.fill: parent
                                                    color: tile.modelData.fitted ? Theme.alpha(Theme.volt, 0.12)
                                                           : tile.small ? Theme.alpha(Theme.carbon, 0.6) : "transparent"
                                                    border.width: tile.modelData.fitted ? 2 : 0
                                                    border.color: Theme.volt
                                                }
                                                Rectangle {
                                                    visible: tile.index > 0
                                                    width: 1
                                                    height: parent.height
                                                    color: Theme.alpha(Theme.line, 0.7)
                                                }
                                                TyreArt {
                                                    id: art

                                                    anchors.horizontalCenter: parent.horizontalCenter
                                                    y: tile.small ? 40 : 16
                                                    width: tile.small ? 72 : 120
                                                    height: width
                                                    compound: tile.modelData.compound
                                                }
                                                UiText {
                                                    id: compound

                                                    anchors.horizontalCenter: parent.horizontalCenter
                                                    y: 146
                                                    role: "disp"
                                                    size: tile.small ? 15 : 20
                                                    lineHeightFactor: 1
                                                    text: tile.modelData.name
                                                }
                                                Rectangle {
                                                    objectName: tile.modelData.fitted ? "showFitted" : ""
                                                    visible: tile.modelData.fitted
                                                    anchors.horizontalCenter: parent.horizontalCenter
                                                    y: 174
                                                    width: fitted.implicitWidth + 16
                                                    height: 21
                                                    radius: Theme.nubRadius
                                                    color: Theme.volt

                                                    UiText {
                                                        id: fitted

                                                        anchors.centerIn: parent
                                                        role: "chipText"
                                                        tracking: 0.06
                                                        lineHeightFactor: 1
                                                        color: Theme.void_
                                                        text: "Fitted"
                                                    }
                                                }
                                                Rectangle {
                                                    anchors.bottom: parent.bottom
                                                    width: parent.width
                                                    height: 6
                                                    color: art.band
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                    // Into the dark
                    Rectangle {
                        id: dark

                        x: -40
                        y: -24
                        width: scene.width
                        height: scene.height
                        opacity: 0
                        color: Theme.void_

                        SequentialAnimation {
                            running: true

                            PauseAnimation {
                                duration: tyres.dive
                            }
                            NumberAnimation { target: dark; property: "opacity"; to: 0.22; duration: 330 }
                            NumberAnimation { target: dark; property: "opacity"; to: 0.88; duration: 495; easing.type: Easing.InQuad }
                            NumberAnimation { target: dark; property: "opacity"; to: 1; duration: 275 }
                        }
                    }
                }
            }

            Component {
                id: gridIntro

                Item {
                    Slam {
                        anchors.bottom: parent.bottom
                        anchors.bottomMargin: 27
                        anchors.horizontalCenter: parent.horizontalCenter
                        size: 92
                        text: "Starting grid"
                        items: scene.card.items ?? []
                        after: 260
                    }
                }
            }

            Component {
                id: gridPair

                Item {
                    Repeater {
                        model: scene.card.cards ?? []

                        GridCard {
                            required property var modelData
                            required property int index

                            who: modelData
                            onLeft: index === 0
                            x: onLeft ? 0 : parent.width - width
                            y: parent.height - height
                        }
                    }
                }
            }

            Component {
                id: fieldCard

                Item {
                    ShowItem {
                        anchors.bottom: parent.bottom
                        enters: "wipe"
                        width: parent.width
                        height: field.height

                        ShowSheet {
                            id: field

                            width: parent.width

                            Column {
                                width: parent.width

                                Heading {
                                    text: "The field"
                                }
                                Grid {
                                    id: names

                                    readonly property var drivers: scene.card.drivers ?? []

                                    width: parent.width
                                    columns: 4

                                    Repeater {
                                        model: names.drivers

                                        ShowItem {
                                            id: driver

                                            required property var modelData
                                            required property int index
                                            readonly property bool mine: modelData.player

                                            objectName: "showDriver"
                                            width: names.width / 4
                                            height: 44
                                            after: 160 + index * 75

                                            Rectangle {
                                                anchors.fill: parent
                                                color: driver.mine ? Theme.volt : "transparent"
                                            }
                                            Rectangle {
                                                anchors.right: parent.right
                                                width: 1
                                                height: parent.height
                                                color: Theme.alpha(Theme.line, 0.65)
                                            }
                                            Rectangle {
                                                anchors.bottom: parent.bottom
                                                width: parent.width
                                                height: 1
                                                color: Theme.alpha(Theme.line, 0.65)
                                            }
                                            Row {
                                                id: marks

                                                x: 16
                                                anchors.verticalCenter: parent.verticalCenter
                                                spacing: 10

                                                Rectangle {
                                                    anchors.verticalCenter: parent.verticalCenter
                                                    width: 6
                                                    height: 24
                                                    color: driver.modelData.colour
                                                    border.width: driver.mine ? 1 : 0
                                                    border.color: Theme.alpha(Theme.void_, 0.5)
                                                }
                                                UiText {
                                                    anchors.verticalCenter: parent.verticalCenter
                                                    role: "mono"
                                                    size: 14
                                                    weight: 800
                                                    color: driver.mine ? Theme.void_ : Theme.fog
                                                    text: driver.modelData.number ?? driver.modelData.code
                                                }
                                            }
                                            DriverName {
                                                x: marks.x + marks.width + 10
                                                width: code.x - x - 8
                                                anchors.verticalCenter: parent.verticalCenter
                                                who: driver.modelData
                                                firstInk: driver.mine ? Theme.alpha(Theme.void_, 0.85) : Theme.fog
                                                lastInk: driver.mine ? Theme.void_ : Theme.chalk
                                            }
                                            UiText {
                                                id: code

                                                anchors.right: parent.right
                                                anchors.rightMargin: 14
                                                anchors.verticalCenter: parent.verticalCenter
                                                role: "mono"
                                                size: 11
                                                weight: 700
                                                tracking: 0.08
                                                color: Theme.slate
                                                text: driver.mine ? "" : driver.modelData.code
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }

            Component {
                id: carCard

                Item {
                    SceneBug {
                        title: scene.card.name ?? ""
                        accent: scene.card.round ?? ""
                    }
                    ShowItem {
                        anchors.bottom: parent.bottom
                        enters: "left"
                        width: 520
                        height: car.height

                        ShowSheet {
                            id: car

                            width: parent.width

                            Column {
                                width: parent.width

                                Item {
                                    width: parent.width
                                    height: names.height + 24

                                    Blade {
                                        x: 28
                                        y: 12
                                        width: 6
                                        height: names.height
                                    }
                                    Column {
                                        id: names

                                        x: 42
                                        y: 12
                                        width: parent.width - 60
                                        spacing: 2

                                        UiText {
                                            objectName: "showCar"
                                            width: parent.width
                                            role: "disp"
                                            size: 32
                                            lineHeightFactor: 1.25
                                            elide: Text.ElideRight
                                            text: scene.card.title ?? ""
                                        }
                                        UiText {
                                            visible: text !== ""
                                            role: "mono"
                                            size: 13
                                            weight: 700
                                            color: Theme.fog
                                            text: scene.card.sub ?? ""
                                        }
                                    }
                                    Rectangle {
                                        anchors.bottom: parent.bottom
                                        width: parent.width
                                        height: 1
                                        color: Theme.line
                                    }
                                }
                                Specs {
                                    id: specs

                                    columns: 2
                                    facts: scene.card.specs ?? []
                                }
                                ShowItem {
                                    visible: aim.text !== ""
                                    after: 450 + specs.facts.length * 160
                                    width: parent.width
                                    height: visible ? 46 : 0

                                    Rectangle {
                                        anchors.fill: parent
                                        color: Theme.alpha(Theme.volt, 0.1)
                                    }
                                    Rectangle {
                                        x: 20
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: 8
                                        height: 8
                                        radius: 4
                                        color: Theme.volt
                                    }
                                    UiText {
                                        id: aim

                                        objectName: "showAim"
                                        x: 38
                                        anchors.verticalCenter: parent.verticalCenter
                                        role: "mono"
                                        size: 16
                                        weight: 800
                                        color: Theme.volt
                                        text: scene.card.target ?? ""
                                    }
                                }
                            }
                        }
                    }
                }
            }

            Component {
                id: readyCard

                Item {
                    Slam {
                        id: slam

                        anchors.bottom: go.top
                        anchors.bottomMargin: 24
                        anchors.horizontalCenter: parent.horizontalCenter
                        size: 70
                        text: scene.card.name ?? ""
                        items: scene.card.items ?? []
                        after: 180
                    }
                    ShowItem {
                        id: go

                        anchors.bottom: parent.bottom
                        anchors.bottomMargin: 27
                        anchors.horizontalCenter: parent.horizontalCenter
                        after: 300
                        width: start.width
                        height: start.height

                        // Without the focus: the space bar that skipped to here would press it as it is let go
                        Pill {
                            id: start

                            objectName: "showGo"
                            primary: true
                            large: true
                            text: scene.card.button ?? ""
                            keys: Navigation.mode === "pad" ? [["pad", "a"]] : [["key", "Enter"]]
                            onClicked: page.show.start()
                        }
                    }
                }
            }

            // Out of the dark after the wheel, else blades that sweep over the picture
            Rectangle {
                id: light

                width: parent.width
                height: parent.height
                visible: scene.modelData.before === "tyres"
                color: Theme.void_

                NumberAnimation {
                    target: light
                    property: "opacity"
                    running: light.visible
                    from: 1
                    to: 0
                    duration: 420
                    easing.type: Easing.OutQuad
                }
            }
            Item {
                id: cut

                readonly property bool small: scene.modelData.before === "gridPair" && scene.modelData.scene === "gridPair"
                property real gone: 0

                width: parent.width
                height: parent.height
                clip: true
                visible: gone < 1 && !["", "tyres"].includes(scene.modelData.before) && scene.modelData.scene !== "circuit"

                NumberAnimation on gone {
                    from: 0
                    to: 1
                    duration: cut.small ? 320 : 400
                    easing.type: Easing.BezierSpline
                    easing.bezierCurve: [0.32, 0, 0.18, 1, 1, 1]
                }
                Row {
                    height: parent.height
                    x: (parent.width - width) / 2 + (2 * cut.gone - 1) * 1.17 * parent.width
                    opacity: Math.min(1, cut.gone * 6, (1 - cut.gone) * 5)
                    transform: Matrix4x4 {
                        matrix: Qt.matrix4x4(1, -0.287, 0, 0.143 * cut.height, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1)
                    }

                    Repeater {
                        model: cut.small ? [[16, Theme.volt], [4, Theme.alpha(Theme.chalk, 0.85)]]
                                         : [[24, Theme.volt], [6, Theme.chalk], [300, Theme.alpha(Theme.void_, 0.95)], [8, Theme.alpha(Theme.volt, 0.75)]]

                        Rectangle {
                            required property var modelData

                            width: modelData[0]
                            height: cut.height
                            color: modelData[1]
                            antialiasing: true
                        }
                    }
                }
            }
        }
    }

    // On, over all of it, or straight into the drive
    Row {
        id: ways

        visible: page.show.scene !== "ready"
        anchors.right: parent.right
        anchors.rightMargin: 40 * page.fit
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 14 * page.fit
        scale: page.fit
        transformOrigin: Item.BottomRight
        spacing: 8

        readonly property var press: Navigation.mode === "pad" ? ["pad", "a"] : ["key", "Space"]

        Pill {
            objectName: "showNext"
            text: "Next"
            keys: [ways.press]
            onClicked: page.show.next()
        }
        Pill {
            objectName: "showSkip"
            text: "Skip"
            // Two presses
            keys: [ways.press, ways.press]
            onClicked: page.show.skip()
        }
        Pill {
            objectName: "showStart"
            primary: true
            text: "Start"
            keys: Navigation.mode === "pad" ? [] : [["key", "Enter"]]
            onClicked: page.show.start()
        }
    }
    Rectangle {
        visible: ways.visible
        anchors.bottom: parent.bottom
        width: parent.width
        height: 2
        color: Theme.alpha(Theme.line, 0.6)

        Rectangle {
            width: parent.width * page.show.share
            height: 2
            color: Theme.volt
        }
    }
}
