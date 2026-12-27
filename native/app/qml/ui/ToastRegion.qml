import QtQuick
import LibreCorsa.Native

// Where toasts appear (the web's ToastRegion and useToasts): bottom centre, 24 px up. `show` adds one that leaves on
// its own after `duration` ms; at most three at once, the oldest leaving first. Put it over the whole window.
Item {
    id: region

    property int duration: 4000

    function show(message, tone) {
        if (toasts.count === 3)
            toasts.remove(0);
        toasts.append({ message: message, kind: tone || "neutral", born: Date.now() });
        sweep.restart();
        UiSounds.cue("notify");
    }

    ListModel {
        id: toasts
    }
    // Takes away the toasts that have had their time
    Timer {
        id: sweep

        interval: 100
        repeat: true
        onTriggered: {
            const now = Date.now();
            while (toasts.count > 0 && now - toasts.get(0).born >= region.duration)
                toasts.remove(0);
            if (toasts.count === 0)
                stop();
        }
    }

    Column {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 24
        width: Math.min(implicitWidth, region.width - 32)
        spacing: 8

        Repeater {
            model: toasts

            Toast {
                id: one

                required property string message
                required property string kind

                anchors.horizontalCenter: parent.horizontalCenter
                width: Math.min(implicitWidth, region.width - 32)
                text: message
                tone: kind
                // Rises 8 px into place as it fades in
                opacity: 0
                transform: Translate {
                    id: rise

                    y: 8
                }
                Component.onCompleted: arrive.start()

                ParallelAnimation {
                    id: arrive

                    NumberAnimation {
                        target: one
                        property: "opacity"
                        to: 1
                        duration: 200
                        easing.type: Easing.BezierSpline
                        easing.bezierCurve: Theme.ease
                    }
                    NumberAnimation {
                        target: rise
                        property: "y"
                        to: 0
                        duration: 200
                        easing.type: Easing.BezierSpline
                        easing.bezierCurve: Theme.ease
                    }
                }
            }
        }
    }
}
