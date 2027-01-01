pragma ComponentBehavior: Bound

import QtQuick
import "../ui"

// How a race's score came about (the web's ScoreBreakdown)
Column {
    id: sum

    /// CareerPages::round's `score`
    property var score: ({})

    component Head: Item {
        id: head

        property string label
        property string value

        width: sum.width
        height: 26

        UiText {
            anchors.verticalCenter: parent.verticalCenter
            role: "rowLabel"
            size: 14
            text: head.label
        }
        UiText {
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            role: "data"
            size: 14
            color: Theme.chalk
            text: head.value
        }
    }
    component Lines: Column {
        id: lines

        property var list: []

        width: sum.width
        bottomPadding: 6

        Repeater {
            model: lines.list

            Item {
                id: line

                required property var modelData
                required property int index

                x: 12
                width: lines.width - 12
                height: 23

                Rectangle {
                    visible: line.index > 0
                    width: parent.width
                    height: 1
                    color: Theme.alpha(Theme.line, 0.6)
                }
                UiText {
                    anchors.verticalCenter: parent.verticalCenter
                    size: 13
                    color: line.modelData.lit ? Theme.fog : Theme.slate
                    text: line.modelData.label
                }
                Row {
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter

                    UiText {
                        role: "data"
                        size: 13
                        color: line.modelData.lit ? Theme.chalk : Theme.slate
                        text: line.modelData.points
                    }
                    UiText {
                        visible: line.modelData.most !== ""
                        role: "mono"
                        size: 13
                        color: Theme.dim
                        text: ` / ${line.modelData.most}`
                    }
                }
            }
        }
    }

    Head {
        label: "Performance"
        value: sum.score.performance || ""
    }
    Lines {
        list: sum.score.lines || []
    }
    Head {
        label: "Bonuses"
        value: sum.score.bonuses || ""
    }
    Lines {
        list: sum.score.bonusLines || []
    }
    Rectangle {
        width: parent.width
        height: 1
        color: Theme.line
    }
    Head {
        height: 34
        label: "Multiplier"
        value: sum.score.multiplier || ""
    }
    Flow {
        x: 12
        width: parent.width - 12
        spacing: 6

        Repeater {
            model: sum.score.parts || []

            Rectangle {
                id: chip

                required property var modelData

                width: words.width + 18
                height: 28
                radius: Theme.nubRadius
                color: Theme.well
                border.width: 1
                border.color: Theme.line

                Row {
                    id: words

                    anchors.centerIn: parent
                    spacing: 6

                    UiText {
                        role: "hint"
                        color: Theme.fog
                        text: chip.modelData.label
                    }
                    UiText {
                        role: "data"
                        size: 12
                        lineHeightFactor: 1.4
                        color: Theme.chalk
                        text: chip.modelData.value
                    }
                }
            }
        }
    }
    UiText {
        x: 12
        width: parent.width - 12
        visible: text !== ""
        role: "hint"
        wrapMode: Text.Wrap
        text: sum.score.note || ""
    }
    Item {
        visible: !!sum.score.retries
        x: 12
        width: parent.width - 12
        height: visible ? 30 : 0

        UiText {
            anchors.verticalCenter: parent.verticalCenter
            size: 13
            text: sum.score.retries || ""
        }
        UiText {
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            role: "data"
            size: 13
            color: Theme.loss
            text: sum.score.retryShare || ""
        }
    }
    Item {
        width: parent.width
        height: 10
    }
    Rectangle {
        width: parent.width
        height: 1
        color: Theme.line
    }
    Item {
        width: parent.width
        height: 40

        UiText {
            anchors.verticalCenter: parent.verticalCenter
            role: "rowLabel"
            text: "Race score"
        }
        UiText {
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            role: "data"
            size: 22
            color: Theme.chalk
            text: sum.score.score || ""
        }
    }
    UiText {
        width: parent.width
        horizontalAlignment: Text.AlignRight
        role: "hint"
        text: sum.score.sum || ""
    }
}
