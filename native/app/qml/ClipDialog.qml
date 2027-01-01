import QtQuick
import LibreCorsa.Native
import QtQuick.Controls.Basic as Controls
import "ui"

// Saves what the replay just showed as a video (the web's ClipExport.tsx): how long, with or without the cars' sound,
// then how far it is, then where the file went. Esc, B and Cancel leave it at any time, and nothing half done stays.
Controls.Popup {
    id: dialog

    /// ClipModel
    property var film
    property Item opener
    property int seconds: 30

    readonly property bool busy: film.stage === "recording" || film.stage === "finishing"
    readonly property var lengths: film.lengths
    /// The one chosen, or the nearest below it: the list changes with the sound
    readonly property int length: {
        let out = lengths.length > 0 ? lengths[0].seconds : 1;
        for (const l of lengths)
            if (l.seconds <= seconds)
                out = l.seconds;
        return out;
    }

    function time(s) {
        const whole = Math.max(0, Math.round(s));
        return `${Math.floor(whole / 60)}:${String(whole % 60).padStart(2, "0")}`;
    }
    function named(l) {
        return l.whole ? `Whole replay (${time(l.seconds)})` : l.seconds < 60 ? `${l.seconds} s` : `${l.seconds / 60} min`;
    }
    function megabytes(bytes) {
        return bytes / 1048576;
    }

    parent: Controls.Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(480, (parent ? parent.width : 480) - 32)
    padding: 24
    modal: true
    focus: true
    closePolicy: Controls.Popup.NoAutoClose

    onAboutToShow: {
        opener = parent && parent.Window.window ? parent.Window.activeFocusItem : null;
        film.open = true;
        film.prepare();
        start.focus = true;
    }
    onOpened: UiSounds.cue("open", sheet)
    onClosed: {
        UiSounds.cue("close", sheet);
        film.cancel();
        film.open = false;
        if (opener && opener.visible && opener.enabled)
            opener.forceActiveFocus(Qt.OtherFocusReason);
    }
    // The button that was pressed is gone in the next stage
    Connections {
        target: dialog.film
        function onStageChanged() {
            dialog.aim();
        }
    }
    function aim() {
        const next = film.stage === "setup" ? start : film.stage === "ready" ? folder : busy ? stop : done;
        next.forceActiveFocus(Qt.OtherFocusReason);
    }

    Controls.Overlay.modal: Rectangle {
        color: Theme.alpha(Theme.void_, 0.7)
    }

    enter: Transition {
        NumberAnimation {
            property: "opacity"
            from: 0
            to: 1
            duration: 200
            easing.type: Easing.BezierSpline
            easing.bezierCurve: Theme.ease
        }
    }
    exit: Transition {}

    background: Item {
        BoxShadow {
            anchors.fill: parent
            radius: Theme.sheetRadius
            offsetY: Theme.sheetShadow.y
            blur: Theme.sheetShadow.blur
            colour: Theme.sheetShadow.colour
        }
        Rectangle {
            anchors.fill: parent
            radius: Theme.sheetRadius
            color: Qt.rgba(12 / 255, 14 / 255, 20 / 255, 0.86)
            border.width: 1
            border.color: Theme.white(0.09)
        }
    }

    contentItem: FocusScope {
        id: sheet

        objectName: "clipSheet"
        implicitHeight: column.implicitHeight

        Keys.onPressed: event => event.accepted = dialogNav.takeKey(event.key, event.modifiers, event.isAutoRepeat)

        FocusNav {
            id: dialogNav

            root: sheet
            enabled: dialog.opened
            onBack: dialog.close()
        }

        Column {
            id: column

            width: parent.width
            spacing: 14

            UiText {
                width: parent.width
                role: "h3"
                size: 20
                text: "Export clip"
            }

            // Setup
            UiText {
                width: parent.width
                visible: dialog.film.stage === "setup"
                role: "body"
                text: "Saves a video from the current camera angle, up to the paused point."
                wrapMode: Text.Wrap
            }
            Column {
                width: parent.width
                visible: dialog.film.stage === "setup"

                SettingRow {
                    label: "Clip length"

                    Select {
                        objectName: "clipLengths"
                        implicitWidth: 210
                        options: dialog.lengths.map(l => ({ id: String(l.seconds), label: dialog.named(l) }))
                        value: String(dialog.length)
                        onChosen: id => dialog.seconds = Number(id)
                    }
                }
                SettingRow {
                    label: "Sound"
                    hint: "Includes replay car audio, without music."
                    disabled: !dialog.film.canSound
                    reason: "The game plays no sound now."

                    Toggle {
                        objectName: "clipSound"
                        checked: dialog.film.sound && dialog.film.canSound
                        onToggled: on => dialog.film.sound = on
                    }
                }
            }
            UiText {
                objectName: "clipQuality"
                visible: dialog.film.stage === "setup"
                role: "data"
                size: 12
                // (asked again when the sound is switched, as that changes the lengths too)
                readonly property real bytes: dialog.lengths.length > 0 ? dialog.film.bytes(dialog.length) : 0

                text: `${dialog.film.height}p · ${dialog.film.fps} fps · ${dialog.film.container} · about `
                      + `${Math.max(1, Math.round(dialog.megabytes(bytes)))} MB`
            }

            // Under way
            Column {
                width: parent.width
                spacing: 8
                visible: dialog.busy

                UiText {
                    objectName: "clipProgress"
                    role: "rowLabel"
                    text: dialog.film.stage === "finishing" ? "Finalising file"
                          : dialog.film.left >= 0 ? `Recording video · about ${dialog.time(dialog.film.left)} left` : "Recording video"
                }
                Meter {
                    width: parent.width
                    labelWidth: -12
                    value: dialog.film.progress
                }
                UiText {
                    width: parent.width
                    role: "body"
                    text: "Records frame by frame, so export may take longer than the clip."
                    wrapMode: Text.Wrap
                }
            }

            // Over
            UiText {
                objectName: "clipResult"
                width: parent.width
                visible: ["ready", "stopped", "failed"].includes(dialog.film.stage)
                role: "body"
                color: Theme.chalk
                text: dialog.film.stage === "ready"
                      ? `Clip saved (${dialog.megabytes(dialog.film.size).toFixed(1)} MB): ${dialog.film.file}, in ${dialog.film.folder}`
                      : dialog.film.stage === "stopped" ? "Recording stopped because the replay closed. Nothing was saved."
                      : "Couldn't record the clip. Nothing was saved."
                wrapMode: Text.Wrap
            }

            Item {
                width: parent.width
                height: buttons.height + 4

                Row {
                    id: buttons

                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    spacing: 10

                    Button {
                        id: stop

                        objectName: "clipCancel"
                        visible: dialog.film.stage === "setup" || dialog.busy
                        text: "Cancel"
                        onClicked: dialog.close()
                    }
                    Button {
                        id: done

                        objectName: "clipClose"
                        visible: !stop.visible
                        text: "Close"
                        onClicked: dialog.close()
                    }
                    Button {
                        id: folder

                        objectName: "clipFolder"
                        visible: dialog.film.stage === "ready"
                        variant: "primary"
                        text: "Open folder"
                        onClicked: dialog.film.openFolder()
                    }
                    Button {
                        id: start

                        objectName: "clipStart"
                        visible: dialog.film.stage === "setup"
                        variant: "primary"
                        icon: "download"
                        text: "Export"
                        Nav.entry: true
                        onClicked: dialog.film.begin(dialog.length)
                    }
                }
            }
        }
    }
}
