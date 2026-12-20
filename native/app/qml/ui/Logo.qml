import QtQuick
import QtQuick.Effects

// The LibreCorsa lock-up on dark ground (the web's LibreCorsaLogo, compact): the emblem, then the wordmark, LIBRE in
// chalk and CORSA in volt, with a soft dark shadow that keeps it legible over the scene. `sm` and `md` as the web's.
// The pictures are made by tools/export-logo.ts.
Row {
    id: logo

    property string size: "md"

    readonly property var sizes: ({ sm: { mark: 32, word: 18, gap: 10 }, md: { mark: 44, word: 24, gap: 12 } })
    readonly property var metrics: sizes[size] || sizes.md
    /// The wordmark's width over its height (WORDMARK.width / WORDMARK.em)
    readonly property real wordAspect: 8.055

    spacing: metrics.gap

    Image {
        anchors.verticalCenter: parent.verticalCenter
        width: logo.metrics.mark
        height: logo.metrics.mark
        source: "logo/mark.svg"
        // Drawn large and shrunk: sharp at any scale up to 3
        sourceSize: Qt.size(width * 3, height * 3)
        mipmap: true
        smooth: true
    }
    Item {
        anchors.verticalCenter: parent.verticalCenter
        width: logo.metrics.word * logo.wordAspect
        height: logo.metrics.word

        Image {
            id: word

            anchors.fill: parent
            source: "logo/wordmark.svg"
            // Drawn large and shrunk: sharp at any scale up to 3
            sourceSize: Qt.size(width * 3, height * 3)
            mipmap: true
            smooth: true
            visible: false
        }
        // drop-shadow(0 2px 18px void at 60 %)
        MultiEffect {
            source: word
            anchors.fill: word
            shadowEnabled: true
            shadowColor: Theme.alpha(Theme.void_, 0.6)
            shadowVerticalOffset: 2
            shadowHorizontalOffset: 0
            blurMax: 18
            shadowBlur: 1
            paddingRect: Qt.rect(20, 20, 40, 40)
        }
    }
}
