import "." as Skin
import Mixxx 1.0 as Mixxx
import QtQuick 2.12
import QtQuick.Shapes 1.12
import "Library/Harmony.js" as Harmony
import "Theme"

// Interface profile "Stage" (StageLayout.qml): the column at the left of the
// waveform of a deck, in flat rows like the deck column of a stand-alone
// player: the tab of the deck (a line under it, in the color of the deck while
// it plays), where the track is (phone or USB), its key, the bars left to the
// next saved cue, the size of the loop, and the quantize and key lock toggles.
// Readings and two toggles: play, cue and the mixer stay on the controller.
Rectangle {
    id: root

    required property string group
    readonly property int deckNumber: parseInt(group.replace(/\D/g, ""))
    readonly property bool playing: playControl.value > 0
    readonly property bool looping: loopEnabledControl.value > 0
    readonly property var camelot: Harmony.fromChromaticKey(keyControl.value)
    property var deckPlayer: Mixxx.PlayerManager.getPlayer(group)
    property var currentTrack: deckPlayer ? deckPlayer.currentTrack : null
    readonly property bool hasTrack: currentTrack != null && trackLoadedControl.value > 0

    // The rows share the height of the column: the tab, the toggles and the
    // dividers first, the four readings split what is left (the rest is a
    // black gap at the bottom, between the two decks)
    readonly property int tabHeight: height >= 108 ? 16 : 14
    readonly property int toggleHeight: height >= 108 ? 26 : 22
    readonly property int rowHeight: Math.max(12, Math.floor((height - tabHeight - 2 - toggleHeight - 4 - 1) / 4))
    readonly property int textSize: Math.min(17, rowHeight - 1)
    readonly property int leftPad: 8
    readonly property int textX: 26

    // Where the file is: Android mounts a removable drive as /storage/<name>
    // (/storage/emulated and /storage/self are the phone); a desktop mounts it
    // under /media or /run/media. A track without a location is the phone's.
    function sourceOf(url) {
        let path = String(url || "");
        try {
            path = decodeURIComponent(path);
        } catch (e) {}
        path = path.replace(/^file:\/\//, "");
        if (/^\/storage\/(emulated|self)\//.test(path))
            return "PHONE";
        if (/^\/storage\/[^\/]+\//.test(path) || /^\/(media|run\/media|mnt\/media_rw)\//.test(path))
            return "USB";
        // A content:// URI names the volume by its id ("1A2B-3C4D:Music/...")
        if (/^content:/.test(path) && /[\/:][0-9A-F]{4}-[0-9A-F]{4}[\/:]/i.test(path))
            return "USB";
        return "PHONE";
    }

    // beatloop_size is -1 for a loop that has no standard size (set by hand)
    function sizeText(size) {
        if (!(size > 0))
            return "--";
        return size >= 1 ? String(Math.round(size)) : "1/" + Math.round(1 / size);
    }

    readonly property string sourceName: hasTrack ? sourceOf(currentTrack.trackLocationUrl) : "--"

    // The key: both the traditional name and the Camelot code (in its own
    // color) come from the key control of the deck, which follows the key
    // shift, KEY SYNC and the tempo with the key lock off (keyText is the key
    // of the file and never changes). The font has no flat and sharp signs:
    // plain b and #. Only while the control has no key, the name between
    // brackets of keyText ("5A (Cm)") is shown, alone.
    readonly property var keyMatch: /\(([^)]+)\)/.exec(currentTrack && currentTrack.keyText ? String(currentTrack.keyText) : "")
    readonly property string camelotName: camelot ? Harmony.camelotText(keyControl.value) : ""
    readonly property string keyName: camelot ? Harmony.traditionalText(keyControl.value) : (keyMatch ? keyMatch[1].replace(/♭/g, "b").replace(/♯/g, "#") : "")
    readonly property bool showCamelot: camelotName !== ""

    // The beat countdown: bars and beats from the play point to the next saved
    // cue ahead (the main cue, the hot cues and the saved loops), counted with
    // the BPM of the file (the play point is a time of the file, not of the
    // tempo fader)
    readonly property real duration: durationControl.value
    readonly property real secondsToCue: {
        const rate = sampleRateControl.value;
        if (!(duration > 0) || !(rate > 0))
            return -1;
        const now = duration * playPositionControl.value;
        let best = -1;
        const positions = [cuePointControl.value];
        for (const cue of marks.cues)
            positions.push(cue.pos);
        for (const pos of positions) {
            // Engine samples (two per frame); -1 = not set
            const ahead = pos / 2 / rate - now;
            if (pos > 0 && ahead > 0.01 && (best < 0 || ahead < best))
                best = ahead;
        }
        return best;
    }
    readonly property string countdown: {
        if (secondsToCue < 0 || !(fileBpmControl.value > 0))
            return "";
        const beats = secondsToCue * fileBpmControl.value / 60;
        const bars = Math.floor(beats / 4);
        return (bars < 10 ? "0" : "") + bars + "." + (Math.floor(beats % 4) + 1);
    }

    color: Theme.stageBlack

    Mixxx.ControlProxy {
        id: playControl

        group: root.group
        key: "play"
    }
    Mixxx.ControlProxy {
        id: keyControl

        group: root.group
        key: "key"
    }
    Mixxx.ControlProxy {
        id: loopSizeControl

        group: root.group
        key: "beatloop_size"
    }
    Mixxx.ControlProxy {
        id: loopEnabledControl

        group: root.group
        key: "loop_enabled"
    }
    Mixxx.ControlProxy {
        id: trackLoadedControl

        group: root.group
        key: "track_loaded"
    }
    Mixxx.ControlProxy {
        id: durationControl

        group: root.group
        key: "duration"
    }
    Mixxx.ControlProxy {
        id: playPositionControl

        group: root.group
        key: "playposition"
        // Android: it changes on every audio callback and feeds only the
        // countdown, which changes once a beat; hidden: at most once a second
        updateInterval: !root.visible ? 1000 : (Qt.platform.os === "android" ? 100 : 0)
    }
    Mixxx.ControlProxy {
        id: sampleRateControl

        group: root.group
        key: "track_samplerate"
    }
    Mixxx.ControlProxy {
        id: fileBpmControl

        group: root.group
        key: "file_bpm"
    }
    Mixxx.ControlProxy {
        id: cuePointControl

        group: root.group
        key: "cue_point"
    }
    // The hot cues and saved loops of the track, in engine samples (the same
    // list the overview of the deck draws; made once per track)
    Mixxx.TrackMarks {
        id: marks

        track: root.currentTrack
    }

    // Two pixels of black at the right, between the column and the waveform
    Item {
        id: content

        height: parent.height
        width: parent.width - 2

        // The tab of the deck, white while it plays
        Rectangle {
            id: tab

            color: Theme.stageTab
            height: root.tabHeight
            width: parent.width

            Skin.StageText {
                anchors.left: parent.left
                anchors.leftMargin: root.leftPad
                anchors.verticalCenter: parent.verticalCenter
                color: root.playing ? Theme.white : Theme.stageLabel
                font.letterSpacing: 0.3
                font.pixelSize: root.tabHeight - 3
                text: "DECK " + root.deckNumber
            }
        }
        // The line under the tab: dark teal, the color of the deck while it plays
        Rectangle {
            color: root.playing ? Theme.deckColor(root.group) : Theme.stageTeal
            height: 2
            width: parent.width
            y: root.tabHeight
        }

        // The dividers between the rows: a lighter hairline in the one dp
        // gaps that the rows leave
        Rectangle {
            color: Theme.stageTab2
            height: 4 * root.rowHeight + 4
            width: parent.width
            y: root.tabHeight + 2
        }

        // Source: the phone or a USB drive
        Rectangle {
            id: sourceRow

            color: Theme.stageRow
            height: root.rowHeight
            width: parent.width
            y: root.tabHeight + 2

            // A flash stick drawn with rectangles: plug with two contacts, body, a mark on it
            Item {
                anchors.verticalCenter: parent.verticalCenter
                height: 14
                visible: root.sourceName === "USB"
                width: 12
                x: root.leftPad

                Rectangle {
                    color: Theme.white
                    height: 5
                    width: 6
                    x: 3
                }
                Rectangle {
                    color: Theme.stageRow
                    height: 2
                    width: 1.5
                    x: 4
                    y: 1
                }
                Rectangle {
                    color: Theme.stageRow
                    height: 2
                    width: 1.5
                    x: 6.5
                    y: 1
                }
                Rectangle {
                    color: Theme.white
                    height: 9
                    radius: 1.5
                    width: 10
                    x: 1
                    y: 5
                }
                Rectangle {
                    color: Theme.stageRow
                    height: 5
                    width: 1
                    x: 5.5
                    y: 7
                }
            }
            // A phone: an outline with the speaker slit and the button
            Item {
                anchors.verticalCenter: parent.verticalCenter
                height: 14
                visible: root.sourceName === "PHONE"
                width: 12
                x: root.leftPad

                Rectangle {
                    border.color: Theme.white
                    border.width: 1.3
                    color: "transparent"
                    height: 14
                    radius: 2
                    width: 9
                    x: 1.5
                }
                Rectangle {
                    color: Theme.white
                    height: 1
                    width: 3
                    x: 4.5
                    y: 2.5
                }
                Rectangle {
                    color: Theme.white
                    height: 1.2
                    radius: 0.6
                    width: 2
                    x: 5
                    y: 10.8
                }
            }
            Skin.StageText {
                anchors.left: parent.left
                anchors.leftMargin: root.textX
                anchors.verticalCenter: parent.verticalCenter
                color: root.hasTrack ? Theme.white : Theme.stageDim
                font.pixelSize: root.textSize
                text: root.sourceName
            }
        }
        // Key: its name, and the Camelot code small at the right
        Rectangle {
            id: keyRow

            color: Theme.stageRow
            height: root.rowHeight
            width: parent.width
            y: sourceRow.y + root.rowHeight + 1

            // The icon of the key: a small box with a flat and a sharp
            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                border.color: Theme.stageLabel
                border.width: 1
                color: "transparent"
                height: 12
                visible: root.keyName !== ""
                width: 15
                x: root.leftPad

                Skin.StageText {
                    anchors.centerIn: parent
                    color: Theme.white
                    font.pixelSize: 9
                    font.weight: Theme.weightStrong
                    text: "b#"
                }
            }
            Skin.StageText {
                anchors.left: parent.left
                anchors.leftMargin: root.textX
                anchors.verticalCenter: parent.verticalCenter
                color: root.keyName !== "" ? Theme.white : Theme.stageDim
                elide: Text.ElideRight
                font.pixelSize: root.textSize
                text: root.keyName !== "" ? root.keyName : "--"
                width: Math.min(implicitWidth, parent.width - x - (root.showCamelot ? 26 : 4))
            }
            Skin.StageText {
                anchors.right: parent.right
                anchors.rightMargin: 6
                anchors.verticalCenter: parent.verticalCenter
                // Lighter than on the wheel: its blues are too dark on a dark row
                color: root.camelot ? Qt.lighter(Theme.camelotColor(root.camelot.n), 1.5) : Theme.stageDim
                font.pixelSize: 11
                font.weight: Theme.weightLabel
                text: root.camelotName
                visible: root.showCamelot
            }
        }
        // Bars and beats to the next saved cue: orange while the deck plays
        Rectangle {
            id: barsRow

            color: Theme.stageRow
            height: root.rowHeight
            width: parent.width
            y: keyRow.y + root.rowHeight + 1

            Skin.StageText {
                id: barsText

                anchors.left: parent.left
                anchors.leftMargin: root.leftPad
                anchors.verticalCenter: parent.verticalCenter
                color: root.countdown === "" ? Theme.stageDim : (root.playing ? Theme.stageOrange : Theme.white)
                font.features: Theme.numericFeatures
                font.pixelSize: root.textSize + 2
                text: root.countdown === "" ? "--.-" : root.countdown
            }
            Skin.StageText {
                anchors.baseline: barsText.baseline
                anchors.left: barsText.right
                anchors.leftMargin: 4
                color: barsText.color
                font.pixelSize: 10
                font.weight: Theme.weightLabel
                text: "Bars"
            }
        }
        // Loop: the icon and the size in beats, orange while the loop is on
        Rectangle {
            id: loopRow

            color: Theme.stageRow
            height: root.rowHeight
            width: parent.width
            y: barsRow.y + root.rowHeight + 1

            // The loop icon: a rounded path that returns to an arrow head
            Shape {
                anchors.verticalCenter: parent.verticalCenter
                antialiasing: true
                height: 12
                width: 14
                x: root.leftPad

                ShapePath {
                    capStyle: ShapePath.RoundCap
                    fillColor: "transparent"
                    joinStyle: ShapePath.RoundJoin
                    startX: 5
                    startY: 2.5
                    strokeColor: root.looping ? Theme.stageOrange : Theme.stageDim
                    strokeWidth: 1.6

                    PathLine {
                        x: 10.5
                        y: 2.5
                    }
                    PathArc {
                        direction: PathArc.Clockwise
                        radiusX: 2.5
                        radiusY: 2.5
                        x: 13
                        y: 5
                    }
                    PathLine {
                        x: 13
                        y: 7
                    }
                    PathArc {
                        direction: PathArc.Clockwise
                        radiusX: 2.5
                        radiusY: 2.5
                        x: 10.5
                        y: 9.5
                    }
                    PathLine {
                        x: 2
                        y: 9.5
                    }
                }
                ShapePath {
                    fillColor: root.looping ? Theme.stageOrange : Theme.stageDim
                    startX: 0.5
                    startY: 2.5
                    strokeColor: "transparent"

                    PathLine {
                        x: 5
                        y: -0.8
                    }
                    PathLine {
                        x: 5
                        y: 5.8
                    }
                    PathLine {
                        x: 0.5
                        y: 2.5
                    }
                }
            }
            Skin.StageText {
                anchors.left: parent.left
                anchors.leftMargin: root.textX
                anchors.verticalCenter: parent.verticalCenter
                color: root.looping ? Theme.stageOrange : Theme.stageDim
                font.features: Theme.numericFeatures
                font.pixelSize: root.textSize
                text: root.sizeText(loopSizeControl.value)
            }
        }
        // Quantize and key lock, a half row each
        Row {
            spacing: 1
            y: loopRow.y + root.rowHeight + 1

            Skin.StageToggle {
                group: root.group
                height: root.toggleHeight
                key: "quantize"
                text: "Q"
                width: Math.floor((content.width - 1) / 2)
            }
            Skin.StageToggle {
                group: root.group
                height: root.toggleHeight
                key: "keylock"
                text: "LOCK"
                width: Math.ceil((content.width - 1) / 2)
            }
        }
    }
}
