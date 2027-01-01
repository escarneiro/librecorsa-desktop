import QtQuick
import "../ui"

// The player's own music (the web has its own on its server, which isn't this program's to hand out): how much of it
// was found and where it goes, and under Advanced each piece with its switch, by when it plays
Column {
    id: shelf

    required property QtObject music
    required property var texts
    property bool advanced: false

    readonly property var pools: [{ id: "menu", title: texts.menuTracks }, { id: "race", title: texts.raceTracks },
                                  { id: "results", title: texts.resultsTracks }]
    readonly property var tracks: music.tracks

    function of(pool) {
        return tracks.filter(t => t.pool === pool);
    }

    spacing: 12

    Component.onCompleted: music.refresh()

    Item {
        width: shelf.width
        height: Math.max(words.height, open.height)

        Column {
            id: words

            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - open.width - 16
            spacing: 2

            UiText {
                objectName: "musicFound"
                width: parent.width
                role: "rowLabel"
                text: shelf.tracks.length === 0 ? "No music yet"
                    : shelf.pools.map(p => shelf.of(p.id).length).map((n, i) => `${n} for ${["the menus", "driving", "results and replays"][i]}`).join(" · ")
            }
            UiText {
                width: parent.width
                role: "hint"
                wrapMode: Text.Wrap
                text: "No music comes with this version. Put your own MP3, Ogg Vorbis, FLAC or WAV files in the folders menu, race and results; "
                    + "it is looked through again when you come back here."
            }
            UiText {
                width: parent.width
                role: "hint"
                wrapMode: Text.WrapAnywhere
                text: shelf.music.folder
            }
        }
        Button {
            id: open

            objectName: "openMusicFolder"
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            size: "sm"
            variant: "secondary"
            text: "Open folder"
            onClicked: shelf.music.openFolder()
        }
    }
    Repeater {
        model: shelf.advanced ? shelf.pools : []

        Column {
            id: group

            required property var modelData
            readonly property var own: shelf.of(modelData.id)

            width: shelf.width
            visible: own.length > 0

            UiText {
                role: "hint"
                text: group.modelData.title
            }
            // By their number: a switch keeps the cursor when the list is made anew
            Repeater {
                model: group.own.length

                SettingRow {
                    id: row

                    required property int index
                    readonly property var track: group.own[index] || ({ id: "", title: "", by: "", on: true })

                    objectName: "track-" + track.id
                    x: -8
                    width: group.width + 16
                    label: track.title
                    hint: track.by

                    Toggle {
                        checked: row.track.on
                        onToggled: c => shelf.music.choose(row.track.id, c)
                    }
                }
            }
        }
    }
}
