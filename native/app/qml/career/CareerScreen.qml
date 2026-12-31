pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.Basic as Controls
import LibreCorsa.Native
import "../ui"

// The career (the web's CareerScreen), over the title screen: all careers, or one with its season, ladder and history.
// Esc / B goes from one back to all, then out.
FocusScope {
    id: screen

    /// CareerModel
    required property QtObject careers

    /// Of all careers: "careers" or "past"; of one: "season", "ladder" or "history"
    property string hubTab: "careers"
    property string tab: "season"
    /// "next", "schedule", "standings" or "scoring"
    property string view: "next"
    readonly property var page: careers.career
    readonly property bool one: !!page.id
    readonly property bool raceDone: careers.summary.kind === "race"
    readonly property bool canRace: one && !raceDone && tab === "season" && page.drivable === true
    /// Its place, to put the cursor on the new page's own start when it changes
    readonly property string where: [page.id || "", one ? tab : hubTab, view, raceDone].join()

    signal wentBack

    function open() {
        careers.enter();
        const state = careers.stateView();
        hubTab = state.hub || "careers";
        tab = state.tab || "season";
        view = state.season || "next";
        visible = true;
        forceActiveFocus();
        flick.contentY = 0;
        toMain();
        settle();
    }
    function close() {
        visible = false;
        careers.exit();
        screen.wentBack();
    }
    function toMain() {
        Qt.callLater(() => {
            if (screen.visible && !nav.focusZone("careerMain") && !nav.focusZone("careerViews"))
                nav.focusZone("careerTabs");
        });
    }
    function back() {
        if (one) {
            careers.show("");
            return;
        }
        close();
    }
    function stepTab(by) {
        const ids = tabs.tabs.map(t => t.id);
        const to = ids.indexOf(tabs.value) + by;
        if (to >= 0 && to < ids.length)
            tabs.take(ids[to]);
    }
    /// What just happened comes over the page
    function settle() {
        if (!visible)
            return;
        if (careers.unfinished.left !== undefined) {
            if (!leftCard.visible)
                leftCard.open();
        } else if (careers.summary.kind === "season" && !endCard.visible) {
            endCard.season = careers.summary;
            endCard.open();
        }
    }

    onWhereChanged: {
        flick.contentY = 0;
        if (activeFocus)
            toMain();
    }
    Connections {
        target: screen.careers
        function onChanged() {
            Qt.callLater(screen.settle);
            // The part with the cursor may be gone
            Qt.callLater(() => {
                if (screen.visible && screen.Window.activeFocusItem === screen)
                    screen.toMain();
            });
        }
    }

    function isInside(item, outer) {
        for (let p = item; p; p = p.parent)
            if (p === outer)
                return true;
        return false;
    }
    Connections {
        target: screen.Window.window
        function onActiveFocusItemChanged() {
            const item = screen.visible ? screen.Window.activeFocusItem : null;
            if (!item || !screen.isInside(item, flick.contentItem))
                return;
            const box = item.mapToItem(flick.contentItem, 0, 0, item.width, item.height);
            const margin = 24;
            if (box.y - margin < flick.contentY)
                flick.contentY = box.y < 160 ? 0 : box.y - margin;
            else if (box.y + box.height + margin > flick.contentY + flick.height)
                flick.contentY = Math.max(0, Math.min(flick.contentHeight - flick.height, box.y + box.height + margin - flick.height));
        }
    }

    visible: false
    anchors.fill: parent
    z: 890

    GlassArea {
        anchors.fill: parent
        visible: screen.visible
    }
    Rectangle {
        anchors.fill: parent
        color: Theme.alpha(Theme.void_, 0.9)
        MouseArea {
            anchors.fill: parent
            hoverEnabled: true
            onWheel: w => w.accepted = false
        }
    }

    FocusNav {
        id: nav

        root: screen
        enabled: screen.visible && screen.activeFocus
        autoFocus: false
        onBack: screen.back()
        onPreviousTab: screen.stepTab(-1)
        onNextTab: screen.stepTab(1)
        onStart: {
            if (screen.raceDone && screen.tab === "season")
                screen.careers.closeSummary();
            else if (screen.canRace)
                screen.careers.race();
        }
    }

    Flickable {
        id: flick

        anchors.fill: parent
        anchors.topMargin: 24
        anchors.bottomMargin: 16
        contentWidth: width
        contentHeight: Math.max(height, column.height + 20 + prompts.height)
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        Controls.ScrollBar.vertical: Controls.ScrollBar {}

        Column {
            id: column

            x: (flick.width - width) / 2
            width: Math.min(1280, flick.width - 80)
            spacing: 20

            Item {
                width: parent.width
                height: 61

                Row {
                    height: 44
                    spacing: 12

                    Button {
                        objectName: "careerBack"
                        anchors.verticalCenter: parent.verticalCenter
                        visible: screen.one
                        variant: "ghost"
                        size: "sm"
                        icon: "back"
                        text: "All careers"
                        onClicked: screen.careers.show("")
                    }
                    UiText {
                        anchors.verticalCenter: parent.verticalCenter
                        role: "h1"
                        size: text.length > 16 ? 34 : 44
                        text: screen.one ? screen.page.title : "Career"
                    }
                    Badge {
                        anchors.verticalCenter: parent.verticalCenter
                        visible: screen.one
                        tone: "info"
                        text: screen.page.score || ""
                    }
                }
                Row {
                    anchors.right: parent.right
                    height: 44
                    spacing: 12

                    Tabs {
                        id: tabs

                        objectName: "careerTabs"
                        Nav.zone: "careerTabs"
                        anchors.verticalCenter: parent.verticalCenter
                        size: "sm"
                        previousKey: Navigation.pad ? "" : "Q"
                        nextKey: Navigation.pad ? "" : "E"
                        tabs: screen.one ? [
                            { id: "season", label: "Season" },
                            { id: "ladder", label: "Ladder" },
                            { id: "history", label: "History" }
                        ] : [
                            { id: "careers", label: "Careers" },
                            { id: "past", label: "Past careers" }
                        ]
                        value: screen.one ? screen.tab : screen.hubTab
                        onChosen: id => {
                            if (screen.one)
                                screen.tab = id;
                            else
                                screen.hubTab = id;
                        }
                    }
                    Button {
                        objectName: "careerClose"
                        anchors.verticalCenter: parent.verticalCenter
                        variant: "ghost"
                        size: "sm"
                        icon: "close"
                        text: "Close"
                        prompt: Navigation.pad ? "" : "Esc"
                        onClicked: screen.close()
                    }
                }
                Rectangle {
                    anchors.bottom: parent.bottom
                    width: parent.width
                    height: 1
                    color: Theme.line
                }
            }

            Loader {
                id: body

                width: parent.width
                active: screen.visible
                sourceComponent: !screen.one ? (screen.hubTab === "past" ? past : hub)
                    : screen.tab === "ladder" ? ladder
                    : screen.tab === "history" ? history : season
            }
        }
        PromptBar {
            id: prompts

            x: column.x
            y: flick.contentHeight - height
            width: column.width
            prompts: [
                { action: "move", label: "Move" },
                { action: "select", label: "Select" },
                { action: "tabs", label: "Switch tab" },
                ...(Navigation.pad && screen.canRace ? [{ action: "start", label: "Race" }] : []),
                ...(Navigation.pad && screen.raceDone && screen.tab === "season" ? [{ action: "start", label: "Advance" }] : []),
                { action: "back", label: "Back" }
            ]
        }
    }

    Component {
        id: hub

        Hub {
            Nav.zone: "careerMain"
            careers: screen.careers
            onOpenAsked: id => screen.show(id)
            onStartAsked: discipline => {
                starter.discipline = discipline;
                starter.list = screen.careers.starts(discipline.id);
                starter.open();
            }
            onDeleteAsked: career => {
                deleteCard.career = career;
                deleteCard.open();
            }
        }
    }
    Component {
        id: past

        PastCareers {
            Nav.zone: "careerMain"
            careers: screen.careers
            onOpenAsked: id => screen.show(id)
            onSeasonAsked: (career, n) => {
                archive.season = screen.careers.pastSeason(n, career);
                archive.open();
            }
            onDeleteAsked: career => {
                deleteCard.career = career;
                deleteCard.open();
            }
        }
    }
    Component {
        id: season

        SeasonPage {
            careers: screen.careers
            view: screen.view
            onViewAsked: id => screen.view = id
            onTabAsked: id => screen.tab = id
            onCareersAsked: screen.careers.show("")
            onStartAsked: startCards.start()
            onSwitchAsked: switchCard.open()
            onCircuitsAsked: circuitCard.open()
            onRaceSettingsAsked: raceCard.open()
            onRoundAsked: n => {
                roundCard.round = screen.careers.round(n);
                roundCard.open();
            }
        }
    }
    Component {
        id: ladder

        Ladder {
            Nav.zone: "careerMain"
            careers: screen.careers
            onSeriesAsked: id => {
                seriesCard.series = screen.careers.series(id);
                seriesCard.open();
            }
        }
    }
    Component {
        id: history

        History {
            Nav.zone: "careerMain"
            careers: screen.careers
            onSeasonAsked: n => {
                archive.season = screen.careers.pastSeason(n);
                archive.open();
            }
        }
    }
    function show(id) {
        tab = "season";
        view = "next";
        careers.show(id);
    }

    StartDialogs {
        id: startCards

        careers: screen.careers
    }
    CircuitDialog {
        id: circuitCard

        objectName: "careerCircuitCard"
        careers: screen.careers
    }
    SeriesDialog {
        id: seriesCard

        objectName: "careerSeriesCard"
        careers: screen.careers
        onSeriesTaken: {
            screen.tab = "season";
            screen.view = "next";
        }
        onSeasonAsked: n => {
            close();
            archive.season = screen.careers.pastSeason(n);
            archive.open();
        }
    }
    SeasonDialog {
        id: archive

        objectName: "careerArchiveCard"
        careers: screen.careers
    }
    // A season's end, once: Continue leads on to what it opened
    SeasonDialog {
        id: endCard

        objectName: "careerEndCard"
        careers: screen.careers
        onDismissed: screen.careers.closeSummary()
    }
    ModalSheet {
        id: starter

        property var discipline: ({})
        property var list: []

        objectName: "careerStarterCard"
        wide: true
        title: `${discipline.title || ""}: starting series`

        SeriesGrid {
            Nav.zone: "modalMain"
            width: parent.width
            list: starter.list
            onChosen: id => {
                starter.close();
                screen.tab = "season";
                screen.view = "next";
                screen.careers.begin(starter.discipline.id, id);
            }
        }
    }
    ModalSheet {
        id: switchCard

        objectName: "careerSwitchCard"
        wide: true
        title: "Switch series"
        subtitle: UiText {
            text: "Switch to another open series in this tier before starting the season."
        }

        SeriesGrid {
            Nav.zone: "modalMain"
            width: parent.width
            list: screen.page.choices || []
            onChosen: id => {
                switchCard.close();
                screen.careers.chooseSeries(id);
            }
        }
    }
    ModalSheet {
        id: raceCard

        objectName: "careerRaceCard"
        width: Math.min(680, (parent ? parent.width : 680) - 32)
        title: "Race settings"
        subtitle: Badge {
            tone: "info"
            icon: "overtake"
            text: screen.page.season ? screen.page.season.race.multiplier : ""
        }

        RaceFields {
            Nav.zone: "modalMain"
            width: parent.width
            careers: screen.careers
            race: screen.page.season ? screen.page.season.race : ({})
        }

        footer: Item {
            width: parent ? parent.width : 0
            height: 44

            Button {
                anchors.right: parent.right
                variant: "primary"
                text: "Close"
                onClicked: raceCard.dismiss()
            }
        }
    }
    ModalSheet {
        id: roundCard

        property var round: ({})

        objectName: "careerRoundCard"
        wide: true
        title: round.title || ""
        subtitle: Badges {
            badges: roundCard.round.badges || []
        }

        RoundDebrief {
            width: parent.width
            narrow: true
            round: roundCard.round
        }

        footer: Item {
            width: parent ? parent.width : 0
            height: 44

            Button {
                anchors.right: parent.right
                variant: "primary"
                text: "Close"
                Nav.entry: true
                onClicked: roundCard.dismiss()
            }
        }
    }
    // A round left before its flag is settled first: nothing but its two buttons closes this
    ModalSheet {
        id: leftCard

        readonly property int mulligans: screen.careers.unfinished.left || 0

        function settle(mulligan) {
            close();
            screen.careers.settle(mulligan);
        }

        objectName: "careerLeftCard"
        mustAnswer: true
        title: "Unfinished round"

        UiText {
            width: parent.width
            wrapMode: Text.Wrap
            text: leftCard.mulligans > 0 ? "You left this round early. Use a mulligan to race it again, or retire for zero points."
                                    : "You left this round early with no mulligans left. Retiring records a DNF and zero points."
        }

        footer: Item {
            width: parent ? parent.width : 0
            height: 44

            Button {
                objectName: "careerRetire"
                anchors.right: again.visible ? again.left : parent.right
                anchors.rightMargin: again.visible ? 10 : 0
                variant: "danger"
                text: "Retire from round"
                Nav.entry: !again.visible
                onClicked: leftCard.settle(false)
            }
            Button {
                id: again

                objectName: "careerMulligan"
                anchors.right: parent.right
                visible: leftCard.mulligans > 0
                variant: "primary"
                text: `Use mulligan (${leftCard.mulligans} left)`
                Nav.entry: visible
                onClicked: leftCard.settle(true)
            }
        }
    }
    ConfirmDialog {
        id: deleteCard

        property var career: ({})

        objectName: "careerDeleteCard"
        title: "Delete this career?"
        text: `This removes ${career.title || ""} and its season history from your save. You can't undo this.`
        confirmLabel: "Delete career"
        icon: "delete"
        onConfirmed: {
            screen.careers.remove(career.id);
            // The button it was opened by is gone
            screen.toMain();
        }
    }
}
