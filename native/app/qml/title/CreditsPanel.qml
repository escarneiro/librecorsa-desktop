import QtQuick
import LibreCorsa.Native
import "../ui"

// Credits (the web's Credits panel, with what this version is made of): a lead line, then rows of who made what and
// under which licence. The full texts are in CREDITS.md and native/third_party. Each row takes the cursor, so that a
// pad scrolls through them; their links open with the mouse.
Column {
    id: credits

    /// [{title, lead, car}]
    property var shipped: []

    readonly property bool twoColumns: width >= 2 * 320 + 32
    readonly property real columnWidth: twoColumns ? (width - 32) / 2 : width

    readonly property var firstColumn: [
        { title: "LibreCorsa",
          lead: "The racing sim this is a version of, by Alp Yalay and its contributors: its physics, controls, force feedback, sound, HUD and menus are ported from it. "
                + link("https://librecorsa.org", "librecorsa.org") + " · " + link("https://github.com/librecorsa/librecorsa", "github.com")
                + " · " + link("https://www.gnu.org/licenses/agpl-3.0.html", "AGPL-3.0-or-later") },
        { title: "This version",
          lead: "LibreCorsa Desktop, made separately from the official game, with its author's agreement to the name. Report its problems here, not to LibreCorsa. "
                + link("https://github.com/escarneiro/librecorsa-desktop", "github.com") },
        { title: "Car",
          lead: "1958 Pontiac Bonneville: port, physics, engine loops and skins by " + link("https://streetcorsamods.com/", "Street Corsa Mods")
                + " · " + link(ccBySa, "CC BY-NC-SA 4.0") + " (engine loops " + link(ccBy, "CC BY 4.0") + "). 3D model \u201c1958 Pontiac Bonneville hardtop\u201d by everhard · "
                + link(ccBy, "CC BY 4.0") + ". Its emblem, model names and tyre lettering belong to their owners." },
        { title: "Physics data",
          lead: "Volkswagen Scirocco GTX 16V, the road car the Bonneville's physics build on: from the Assetto Corsa car by "
                + link("https://www.gtplanet.net/forum/members/pfalzdriver.315633/", "Pfalzdriver") + ", used in LibreCorsa with the author's permission." },
        { title: "Spotter",
          lead: "Its three voices, by " + link("https://github.com/adamikoo", "adamikoo") + " with " + link("https://huggingface.co/hexgrad/Kokoro-82M", "Kokoro-82M")
                + " · " + link("http://www.apache.org/licenses/LICENSE-2.0", "Apache 2.0") },
        { title: "Circuit",
          lead: "Test Pad, made for LibreCorsa from code · " + link("https://creativecommons.org/publicdomain/zero/1.0/", "CC0 1.0") }
    ]
    readonly property var secondColumn: [
        { title: "Ported code",
          lead: "Web Audio from " + link("https://chromium.googlesource.com/chromium/src", "Chromium") + " 157 (the Chromium Authors) · BSD 3-Clause. "
                + "Maths from " + link("https://github.com/v8/v8", "V8") + ", after Sun's fdlibm · BSD 3-Clause. "
                + "KTX2 pictures through " + link("https://github.com/BinomialLLC/basis_universal", "Basis Universal") + " by Binomial LLC · Apache 2.0. "
                + "Materials, sky and reflections from " + link("https://threejs.org", "Three.js") + " · MIT. "
                + "The tone curve from Polyphony Digital's reference code · MIT. "
                + "Steering assist and force feedback cues after " + link("https://github.com/adam10603", "Adam D.") + "'s AC-Advanced-Gamepad-Assist and FFB Toolbox · MIT." },
        { title: "Libraries",
          lead: link("https://www.qt.io", "Qt 6") + " · LGPL 3. " + link("https://libsdl.org", "SDL 3") + " · zlib. " + link("https://zlib.net", "zlib") + " · zlib. "
                + "The Vulkan loader · Apache 2.0. " + link("https://github.com/zeux/meshoptimizer", "meshoptimizer") + " · MIT. "
                + link("https://github.com/nlohmann/json", "JSON for Modern C++") + " · MIT. "
                + link("https://github.com/nothings/stb", "stb_image") + " · public domain. " + link("https://xiph.org/vorbis/", "libvorbis") + " · BSD 3-Clause." },
        { title: "Faces and icons",
          lead: "Geist Mono by Vercel, with basement.studio, and Chakra Petch by the Chakra Petch Project Authors · "
                + link("https://openfontlicense.org", "SIL Open Font Licence 1.1") + ". Icons from " + link("https://lucide.dev", "Lucide")
                + " (Lucide Contributors · ISC), some of them from Feather by Cole Bemis · MIT." },
        { title: "The name and logo",
          lead: "LibreCorsa's name and logo are Alp Yalay's trademarks, and are not covered by the code's licence. This version uses the name with the author's agreement." }
    ]

    readonly property string ccBy: "http://creativecommons.org/licenses/by/4.0/"
    readonly property string ccBySa: "http://creativecommons.org/licenses/by-nc-sa/4.0/"

    function link(href, words) {
        return `<a href="${href}">${words}</a>`;
    }

    spacing: 18

    UiText {
        width: Math.min(760, parent.width)
        role: "rowLabel"
        size: credits.width >= 640 ? 20 : 18
        lineHeightFactor: 1.375
        wrapMode: Text.Wrap
        text: "A native desktop version of LibreCorsa, the open-source racing sim, ported from its web version to C++, Vulkan, Qt and SDL, and checked against it."
    }

    // Who made the cars and circuits that come with the game, from their own packages. None in a build without them.
    Column {
        objectName: "shippedCredits"
        width: parent.width
        visible: credits.shipped.length > 0
        spacing: 12

        Repeater {
            model: [
                { heading: "The cars", rows: credits.shipped.filter(c => c.car) },
                { heading: "The circuits", rows: credits.shipped.filter(c => !c.car) }
            ]
            delegate: Column {
                id: kind

                required property var modelData

                width: parent.width
                visible: modelData.rows.length > 0
                spacing: 12

                UiText {
                    width: parent.width
                    role: "title"
                    text: kind.modelData.heading
                }
                Grid {
                    width: parent.width
                    columns: credits.twoColumns ? 2 : 1
                    columnSpacing: 32

                    Repeater {
                        model: kind.modelData.rows
                        delegate: CreditRow {
                            width: credits.columnWidth
                        }
                    }
                }
            }
        }
        UiText {
            width: parent.width
            topPadding: 14
            role: "title"
            text: "The game"
        }
    }

    Grid {
        width: parent.width
        columns: credits.twoColumns ? 2 : 1
        columnSpacing: 32

        Column {
            width: credits.columnWidth

            Repeater {
                model: credits.firstColumn
                delegate: CreditRow {}
            }
        }
        Column {
            width: credits.columnWidth

            Repeater {
                model: credits.secondColumn
                delegate: CreditRow {}
            }
        }
    }

    UiText {
        width: parent.width
        topPadding: 14
        role: "body"
        wrapMode: Text.Wrap
        textFormat: Text.StyledText
        linkColor: Theme.chalk
        text: "Every notice in full: " + credits.link("https://github.com/escarneiro/librecorsa-desktop/blob/main/CREDITS.md", "CREDITS.md")
              + " and " + credits.link("https://github.com/escarneiro/librecorsa-desktop/tree/main/native/third_party", "native/third_party") + "."
        onLinkActivated: href => Qt.openUrlExternally(href)

        Rectangle {
            width: parent.width
            height: 1
            color: Theme.line
        }
        HoverHandler {
            cursorShape: parent.hoveredLink !== "" ? Qt.PointingHandCursor : Qt.ArrowCursor
        }
    }

    // A credit: who made what, under which licence (the web's CreditRow), below a hairline
    component CreditRow: Item {
        id: row

        required property var modelData

        width: parent ? parent.width : 0
        height: words.height + 32
        activeFocusOnTab: true

        Rectangle {
            width: parent.width
            height: 1
            color: Theme.line
        }
        Ring {
            anchors.fill: parent
            anchors.topMargin: 4
            anchors.bottomMargin: 4
            partRadius: Theme.rowRadius
            thickness: 2
            colour: Theme.volt
            visible: row.activeFocus && Navigation.focusShown
        }
        Column {
            id: words

            y: 16
            width: parent.width
            spacing: 6

            UiText {
                width: parent.width
                role: "rowLabel"
                text: row.modelData.title
            }
            UiText {
                width: parent.width
                role: "body"
                wrapMode: Text.Wrap
                textFormat: Text.StyledText
                linkColor: Theme.chalk
                text: row.modelData.lead
                onLinkActivated: href => Qt.openUrlExternally(href)

                HoverHandler {
                    cursorShape: parent.hoveredLink !== "" ? Qt.PointingHandCursor : Qt.ArrowCursor
                }
            }
        }
    }
}
