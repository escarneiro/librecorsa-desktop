pragma ComponentBehavior: Bound

import QtQuick
import LibreCorsa.Native
import "../ui"

// What the converter is doing, on the Mods panel: the steps of the car or circuit it is at, with a bar, and what became
// of those before it.
Rectangle {
    id: card

    /// Converter
    required property QtObject converter
    readonly property bool busy: converter.running !== ""
    /// Something to tell
    readonly property bool tells: busy || converter.results.length > 0

    height: column.height + 32
    visible: tells
    radius: Theme.tileRadius
    color: Theme.white(0.03)
    border.width: 1
    border.color: busy ? Theme.keyline : Theme.line

    Column {
        id: column

        x: 18
        y: 16
        width: parent.width - 36
        spacing: 12

        Item {
            width: parent.width
            height: Math.max(title.height, stop.height)

            LoadingDots {
                id: dots

                anchors.verticalCenter: parent.verticalCenter
                visible: card.busy
                colour: Theme.volt
            }
            UiText {
                id: title

                objectName: "converterTitle"
                anchors.verticalCenter: parent.verticalCenter
                x: dots.visible ? dots.width + 12 : 0
                width: (stop.visible ? stop.x : away.x) - x - 12
                role: "title"
                size: 18
                lineHeightFactor: 1.2
                elide: Text.ElideRight
                text: {
                    const c = card.converter;
                    if (c.running === "tools")
                        return "Setting up the converter";
                    if (c.running === "convert")
                        return "Converting " + c.name + (c.count > 1 ? " (" + Math.max(1, c.index) + " of " + c.count + ")" : "");
                    const well = c.results.filter(r => r.state === "done").length;
                    if (well === c.results.length)
                        return well === 1 ? c.results[0].name + " is converted" : well + " converted";
                    return c.results.length === 1 ? (c.results[0].state === "stopped" ? "Stopped" : "That didn't work")
                                                  : well + " of " + c.results.length + " converted";
                }
            }
            Button {
                id: stop

                objectName: "converterStop"
                x: parent.width - width
                visible: card.busy
                size: "sm"
                icon: "close"
                text: "Stop"
                onClicked: card.converter.stop()
            }
            Button {
                id: away

                objectName: "converterForget"
                x: parent.width - width
                visible: !card.busy
                size: "sm"
                variant: "ghost"
                text: "Close"
                onClicked: card.converter.forget()
            }
        }

        // The last few steps: a circuit of several layouts has dozens
        Column {
            width: parent.width
            visible: card.busy
            spacing: 6

            Repeater {
                model: card.busy ? card.converter.steps.slice(-5) : []

                delegate: Row {
                    id: step

                    required property var modelData
                    readonly property bool now: modelData.state === "running"

                    spacing: 8

                    Item {
                        width: 16
                        height: 20

                        Icon {
                            anchors.centerIn: parent
                            visible: !step.now
                            name: "check"
                            size: 14
                            colour: Theme.gain
                        }
                        StatusDot {
                            anchors.centerIn: parent
                            visible: step.now
                            colour: Theme.volt
                            live: true
                        }
                    }
                    UiText {
                        role: "body"
                        weight: step.now ? 600 : 400
                        color: step.now ? Theme.chalk : Theme.slate
                        text: step.modelData.title
                    }
                }
            }
        }
        // Only some steps say how far they are
        Column {
            width: parent.width
            visible: card.busy && card.converter.progress >= 0
            spacing: 6

            Rectangle {
                id: track

                width: parent.width
                height: 6
                radius: 3
                color: Theme.titanium
                clip: true

                Rectangle {
                    width: Math.max(0, card.converter.progress) * parent.width
                    height: parent.height
                    radius: 3
                    color: Theme.volt
                }
            }
            UiText {
                width: parent.width
                role: "hint"
                elide: Text.ElideRight
                text: Math.round(card.converter.progress * 100) + "%  " + card.converter.doing
            }
        }
        UiText {
            width: parent.width
            visible: card.busy
            role: "hint"
            wrapMode: Text.Wrap
            text: card.converter.running === "tools" ? "Python, Node.js and the converter's packages are downloaded, once."
                : "A car takes under a minute, a circuit a few minutes for each layout and up to 6 GB of memory; a very long one, half an hour. You can drive meanwhile: only leaving the game stops it."
        }

        Repeater {
            model: card.converter.results

            delegate: Item {
                id: result

                required property var modelData
                readonly property bool well: modelData.state === "done"

                width: column.width
                height: said.height

                Icon {
                    y: 2
                    name: result.well ? "success" : result.modelData.state === "stopped" ? "remove" : "error"
                    size: 18
                    colour: result.well ? Theme.gain : result.modelData.state === "stopped" ? Theme.slate : Theme.loss
                }
                Column {
                    id: said

                    x: 28
                    width: parent.width - x
                    spacing: 2

                    UiText {
                        width: parent.width
                        role: "rowLabel"
                        elide: Text.ElideRight
                        text: result.modelData.name + (result.modelData.adds !== "" ? "  ·  " + result.modelData.adds : "")
                    }
                    UiText {
                        width: parent.width
                        visible: text !== ""
                        role: "hint"
                        wrapMode: Text.Wrap
                        color: result.well ? Theme.slate : Theme.caution
                        text: result.well ? (result.modelData.credit !== "" ? "By " + result.modelData.credit : "")
                              : result.modelData.state === "stopped" ? "Stopped." : result.modelData.reason
                    }
                    Repeater {
                        model: result.modelData.warnings

                        delegate: UiText {
                            required property string modelData

                            width: said.width
                            role: "hint"
                            wrapMode: Text.Wrap
                            text: "• " + modelData
                        }
                    }
                }
            }
        }
        UiText {
            width: parent.width
            visible: !card.busy && card.converter.results.some(r => r.state === "done")
            role: "hint"
            wrapMode: Text.Wrap
            text: "Most content of other games is for your own use only: don't share the packages unless their licence allows it."
        }
        Disclosure {
            width: parent.width
            moreLabel: "Show the converter's log"
            lessLabel: "Hide the log"

            Well {
                width: parent.width
                height: Math.min(260, lines.height + 20)
                clip: true

                UiText {
                    id: lines

                    x: 12
                    // The end of it, which is what is being done
                    y: Math.min(10, parent.height - height - 10)
                    width: parent.width - 24
                    role: "mono"
                    size: 11
                    color: Theme.slate
                    wrapMode: Text.WrapAnywhere
                    text: card.converter.log
                }
            }
        }
    }
}
