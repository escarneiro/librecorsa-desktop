import QtQuick
import LibreCorsa.Native
import "../ui"

// The round just raced, in the next race's place: on with the season, or once more for a mulligan
Card {
    id: done

    required property QtObject careers
    readonly property var round: careers.summary
    readonly property var retry: round.retry || ({})

    padding: 17
    spacing: 12

    Item {
        width: parent.width
        height: Math.max(words.height, buttons.height)

        Column {
            id: words

            width: parent.width - buttons.width - 16
            spacing: 6

            UiText {
                width: parent.width
                role: "h2"
                elide: Text.ElideRight
                text: done.round.title || ""
            }
            Flow {
                width: parent.width
                spacing: 8

                Badges {
                    badges: (done.round.badges || []).slice(0, 1)
                }
                UiText {
                    height: 20
                    verticalAlignment: Text.AlignVCenter
                    role: "hint"
                    text: [done.round.series, done.round.layout].filter(Boolean).join("   ")
                }
                Badges {
                    badges: (done.round.badges || []).slice(1)
                }
            }
        }
        Row {
            id: buttons

            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            spacing: 6

            Button {
                objectName: "careerRetry"
                anchors.verticalCenter: parent.verticalCenter
                visible: done.retry.left !== undefined
                icon: "restart"
                text: "Retry round"
                reason: done.retry.left > 0 ? "" : "No mulligans left"
                onClicked: done.careers.retry()
            }
            Badge {
                anchors.verticalCenter: parent.verticalCenter
                visible: done.retry.left !== undefined
                size: "sm"
                tone: done.retry.left > 0 ? "neutral" : "warn"
                text: done.retry.badge || ""
            }
            Badge {
                anchors.verticalCenter: parent.verticalCenter
                visible: done.retry.left > 0
                size: "sm"
                tone: "warn"
                text: done.retry.share || ""
            }
            Item {
                width: 4
                height: 1
            }
            Button {
                objectName: "careerAdvance"
                variant: "primary"
                size: "lg"
                icon: "next"
                padPrompt: "menu"
                text: "Advance"
                Nav.entry: true
                onClicked: done.careers.closeSummary()
            }
        }
    }
    UiText {
        width: parent.width
        visible: done.retry.left > 0
        horizontalAlignment: Text.AlignRight
        role: "hint"
        wrapMode: Text.Wrap
        text: done.retry.cost || ""
    }
    RoundDebrief {
        width: parent.width
        round: done.round
    }
}
