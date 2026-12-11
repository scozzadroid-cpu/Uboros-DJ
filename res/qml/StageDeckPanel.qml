import "." as Skin
import Mixxx 1.0 as Mixxx
import QtQuick 2.12
import "Theme"

// Interface profile "Stage" (StageLayout.qml): the panel of a deck at the
// bottom of the Play page, in the manner of the deck panel of a stand-alone
// player. A line at the top, the title band (the music note, the title, the
// artist), the block of the deck at the left (its number, with red waves while
// the deck is on air, and the QUANTIZE switch), the SYNC and KEYLOCK
// indicators, the time of the track in big light figures (a tap switches
// between the time left and the time played), the tempo change with the range
// of the fader, the BPM box (orange while the deck is the leader of the sync,
// with its MASTER tag) and, at the bottom, the overview of the whole track with
// the progress bar and the phrases (or the scale of 30 seconds) under it.
// (The strip of the eight hot cues and the pads of the controller are not here
// for now.)
Rectangle {
    id: root

    required property string group
    // A tap on the title band (the title and the artist, not the deck block)
    signal titleTapped
    // False on the Browse page: nothing opens there when the title is tapped
    property bool titleTappable: true
    readonly property int deckNumber: parseInt(group.replace(/\D/g, ""))
    property var deckPlayer: Mixxx.PlayerManager.getPlayer(group)
    property var currentTrack: deckPlayer ? deckPlayer.currentTrack : null
    readonly property bool leader: leaderControl.value > 0
    readonly property real duration: durationControl.value
    readonly property real elapsed: Math.max(0, duration * playPositionControl.value)
    readonly property real remaining: Math.max(0, duration * (1 - playPositionControl.value))
    // The choice of the desktop preferences, shared by both decks and kept in
    // the settings: 0 time played, 1 time left, 2 both (shown as time left,
    // like the other deck views). If the control does not exist the panel
    // keeps its own flag.
    property bool remainWhenAlone: true
    readonly property bool showRemaining: timeModeControl.initialized ? timeModeControl.value !== 0 : remainWhenAlone
    // The time shown, in tenths of a second: cut like a clock, not rounded
    readonly property int tenths: Math.floor((showRemaining ? remaining : elapsed) * 10 + 1e-6)
    // The last 30 s warn in both modes: they say the track ends, whatever the
    // figures show
    readonly property bool ending: playControl.value > 0 && duration > 0 && remaining < 30
    readonly property color timeColor: ending && !blink ? "#ff3030" : Theme.white
    readonly property real tempo: (rateRatioControl.value - 1) * 100
    // Like the deck bar of the other profiles: the BPM of the file times the
    // tempo fader (the local "bpm" of a grid read from a DJ drive wanders by a few
    // hundredths); with SYNC on the tempo that sync matches, the local "bpm"
    readonly property real displayBpm: fileBpmControl.value > 0 && !(syncControl.value > 0) ? fileBpmControl.value * rateRatioControl.value : bpmControl.value
    // A grid read from a DJ drive that could not be checked against the audio
    readonly property bool unsure: currentTrack ? currentTrack.beatsUnsure : false
    // The deck plays on the master output: playing, and its channel fader is up
    readonly property bool onAir: playControl.value > 0 && volumeControl.value > 0.02
    property bool blink: false
    // The lit part of the progress bar is off for a moment while it flashes
    property bool barOff: false

    // Layout (dp): the deck block takes the left, the rest is aligned at its
    // right edge. Two panels side by side leave a pixel of black each, so that
    // the lines and bands of the two do not run together.
    readonly property bool leftPanel: deckNumber % 2 === 1
    readonly property int frameWidth: width - 1
    readonly property int leftWidth: 54
    readonly property int lineHeight: 2
    readonly property int bandHeight: 22
    readonly property int numbersHeight: 44
    readonly property int overviewHeight: 24
    readonly property int barHeight: 4
    readonly property int stripHeight: 7
    readonly property int stripX: leftWidth + 4
    readonly property int stripWidth: frameWidth - stripX - 6
    readonly property int numbersY: lineHeight + bandHeight
    readonly property int overviewY: numbersY + numbersHeight + 2
    readonly property int barY: overviewY + overviewHeight + 1
    readonly property int stripY: barY + barHeight + 1
    // The progress bar: lit while the time goes (from the start to the play
    // point; in the time left mode the rest of the track)
    readonly property int playX: Math.max(0, Math.min(stripWidth - 1, Math.round(stripWidth * playPositionControl.value)))
    readonly property color litColor: Theme.playMarkerColor
    readonly property color unlitColor: "#6c6c6c"

    function toggleTimeMode() {
        if (timeModeControl.initialized)
            timeModeControl.value = showRemaining ? 0 : 1;
        else
            remainWhenAlone = !remainWhenAlone;
    }

    color: Theme.stageBlack
    // A margin under the strips: the bottom edge of the screen is where the
    // system gestures start (and the overview seeks at a touch)
    implicitHeight: stripY + stripHeight + 8

    Mixxx.ControlProxy {
        id: playControl

        group: root.group
        key: "play"
    }
    Mixxx.ControlProxy {
        id: volumeControl

        group: root.group
        key: "volume"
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
        // Android: it changes on every audio callback and feeds only the time
        // text; hidden: at most once a second
        updateInterval: !root.visible ? 1000 : (Qt.platform.os === "android" ? 100 : 0)
    }
    Mixxx.ControlProxy {
        id: timeModeControl

        group: "[Controls]"
        key: "ShowDurationRemaining"
    }
    Mixxx.ControlProxy {
        id: bpmControl

        group: root.group
        key: "bpm"
    }
    Mixxx.ControlProxy {
        id: fileBpmControl

        group: root.group
        key: "file_bpm"
    }
    Mixxx.ControlProxy {
        id: rateRatioControl

        group: root.group
        key: "rate_ratio"
    }
    Mixxx.ControlProxy {
        id: rateRangeControl

        group: root.group
        key: "rateRange"
    }
    Mixxx.ControlProxy {
        id: leaderControl

        group: root.group
        key: "sync_leader"
    }
    Mixxx.ControlProxy {
        id: syncControl

        group: root.group
        key: "sync_enabled"
    }
    Mixxx.ControlProxy {
        id: keylockControl

        group: root.group
        key: "keylock"
    }
    Mixxx.ControlProxy {
        id: quantizeControl

        group: root.group
        key: "quantize"
    }
    // The phrases of the track, as the drive stores them: read once per track,
    // and only by a panel that is shown (the Browse page and the Play page each
    // have two panels, one page is hidden)
    Mixxx.TrackMarks {
        id: marks

        readPhrases: root.visible
        track: root.currentTrack
    }
    Timer {
        interval: 500
        repeat: true
        running: root.ending && root.visible

        onRunningChanged: root.blink = false
        onTriggered: root.blink = !root.blink
    }
    // The progress bar flashes in the last 30 s of a track that plays, quicker in the last 15 s
    Timer {
        interval: root.remaining < 15 ? 125 : 250
        repeat: true
        running: root.ending && root.visible

        onRunningChanged: root.barOff = false
        onTriggered: root.barOff = !root.barOff
    }

    // Everything drawn, inside the pixel of black at the side that faces the other panel
    Item {
        id: frame

        height: parent.height
        width: root.frameWidth
        x: root.leftPanel ? 0 : 1

        // A line over the panel
        Rectangle {
            color: Theme.stageSteel
            height: root.lineHeight
            width: parent.width
        }

        // Title band: the music note, the title, the artist; a tap on it is
        // reported (titleTapped) when the page has a use for it (titleTappable)
        Rectangle {
            id: band

            color: titleTap.pressed && root.titleTappable ? Theme.stageTab : Theme.stageBar
            height: root.bandHeight
            width: parent.width - root.leftWidth
            x: root.leftWidth
            y: root.lineHeight

            Skin.StageText {
                id: note

                anchors.left: parent.left
                anchors.leftMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                color: Theme.white
                font.pixelSize: 17
                text: "♪"
                visible: titleText.text !== ""
            }
            Skin.StageText {
                id: titleText

                anchors.left: note.right
                anchors.leftMargin: 4
                anchors.verticalCenter: parent.verticalCenter
                color: Theme.white
                elide: Text.ElideRight
                font.pixelSize: 17
                font.weight: Font.Light
                text: root.currentTrack ? root.currentTrack.title : ""
                width: Math.min(implicitWidth, (parent.width - 24) * 0.66)
            }
            Skin.StageText {
                anchors.left: titleText.right
                anchors.leftMargin: 10
                anchors.right: parent.right
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                color: Theme.stageLabel
                elide: Text.ElideRight
                font.pixelSize: 14
                text: root.currentTrack ? root.currentTrack.artist : ""
            }
            TapHandler {
                id: titleTap

                enabled: root.titleTappable

                onTapped: root.titleTapped()
            }
        }

        // The deck block: the label, the number between the waves of the deck on
        // air, and the QUANTIZE switch
        Item {
            id: deckBlock

            height: parent.height - root.lineHeight
            width: root.leftWidth
            y: root.lineHeight

            Skin.StageText {
                anchors.horizontalCenter: parent.horizontalCenter
                color: Theme.stageLabel
                font.letterSpacing: 0.3
                font.pixelSize: 9
                font.weight: Theme.weightLabel
                text: "DECK"
                y: 2
            }
            Skin.StageText {
                id: deckNumberText

                anchors.horizontalCenter: parent.horizontalCenter
                color: Theme.white
                font.pixelSize: 30
                font.weight: Font.Light
                text: root.deckNumber
                y: 37 - baselineOffset
            }
            // The waves: shown while the deck plays on the master output
            Skin.StageText {
                anchors.baseline: deckNumberText.baseline
                anchors.baselineOffset: 0
                anchors.right: deckNumberText.left
                anchors.rightMargin: 2
                color: Theme.stageRed
                font.letterSpacing: -4
                font.pixelSize: 24
                font.weight: Font.Light
                text: "(("
                visible: root.onAir
            }
            Skin.StageText {
                anchors.baseline: deckNumberText.baseline
                anchors.baselineOffset: 0
                anchors.left: deckNumberText.right
                anchors.leftMargin: 2
                color: Theme.stageRed
                font.letterSpacing: -4
                font.pixelSize: 24
                font.weight: Font.Light
                text: "))"
                visible: root.onAir
            }
            // QUANTIZE: red while on, gray while off; a tap switches it (the
            // target takes the lower part of the block, but not the bottom
            // edge of the screen, where the system gestures start)
            Item {
                id: quantizeArea

                height: parent.height - 50 - 8
                opacity: quantizeTap.pressed ? 0.55 : 1
                width: parent.width
                y: 50

                Skin.StageText {
                    anchors.horizontalCenter: parent.horizontalCenter
                    color: quantizeControl.value > 0 ? Theme.stageRed : Theme.stageDim
                    font.letterSpacing: 0.2
                    font.pixelSize: 9
                    font.weight: Theme.weightLabel
                    text: "QUANTIZE"
                    y: 4
                }
                Skin.StageText {
                    anchors.horizontalCenter: parent.horizontalCenter
                    color: quantizeControl.value > 0 ? Theme.stageRed : Theme.stageDim
                    font.pixelSize: 22
                    font.weight: Font.Light
                    text: quantizeControl.value > 0 ? "ON" : "OFF"
                    y: 14
                }
                TapHandler {
                    id: quantizeTap

                    onTapped: quantizeControl.value = quantizeControl.value > 0 ? 0 : 1
                }
            }
        }

        // Indicators, time, tempo, BPM
        Item {
            id: numbers

            height: root.numbersHeight
            width: parent.width - root.stripX - 6
            x: root.stripX
            y: root.numbersY

            // The indicators: outlines only, orange while on
            Column {
                id: indicators

                spacing: 4
                width: 50
                y: 3

                Repeater {
                    model: [
                        {
                            "label": "SYNC",
                            "on": syncControl.value > 0
                        },
                        {
                            "label": "KEYLOCK",
                            "on": keylockControl.value > 0
                        }
                    ]

                    Rectangle {
                        required property var modelData

                        border.color: modelData.on ? Theme.stageOrange : Theme.stageDim
                        border.width: 1
                        color: "transparent"
                        height: 17
                        width: 50

                        Skin.StageText {
                            anchors.centerIn: parent
                            color: parent.border.color
                            font.letterSpacing: 0.3
                            font.pixelSize: 10
                            font.weight: Theme.weightLabel
                            text: parent.modelData.label
                        }
                    }
                }
            }

            // The time: big light figures with the tenths small beside them; a
            // tap anywhere on the block switches between time left and time played
            Item {
                id: timeBlock

                height: parent.height
                opacity: timeTap.pressed ? 0.55 : 1
                width: tempoBlock.x - x - 8
                x: indicators.width + 8

                Row {
                    spacing: 3
                    y: 1

                    Skin.StageText {
                        color: Theme.white
                        font.pixelSize: 10
                        font.weight: Theme.weightLabel
                        text: "•"
                    }
                    Skin.StageText {
                        color: root.showRemaining ? Theme.white : Theme.stageDim
                        font.letterSpacing: 0.3
                        font.pixelSize: 10
                        font.weight: Theme.weightLabel
                        text: "REMAIN"
                    }
                    Skin.StageText {
                        color: Theme.stageDim
                        font.pixelSize: 10
                        font.weight: Theme.weightLabel
                        text: "/"
                    }
                    Skin.StageText {
                        color: root.showRemaining ? Theme.stageDim : Theme.white
                        font.letterSpacing: 0.3
                        font.pixelSize: 10
                        font.weight: Theme.weightLabel
                        text: "TIME"
                    }
                }
                Skin.StageText {
                    id: timeText

                    color: root.timeColor
                    font.features: Theme.numericFeatures
                    font.pixelSize: 36
                    font.weight: Font.Light
                    fontSizeMode: Text.HorizontalFit
                    minimumPixelSize: 24
                    text: {
                        if (root.duration <= 0)
                            return "-:--";
                        const seconds = Math.floor(root.tenths / 10);
                        const rest = seconds % 60;
                        return (root.showRemaining ? "-" : "") + Math.floor(seconds / 60) + ":" + (rest < 10 ? "0" : "") + rest;
                    }
                    // The figures sit on a line 38 dp from the top, whatever the
                    // line height of the font; the room left by the tenths
                    width: Math.max(40, parent.width - tenthsText.implicitWidth - 2)
                    y: 38 - baselineOffset
                }
                Skin.StageText {
                    id: tenthsText

                    anchors.baseline: timeText.baseline
                    anchors.left: timeText.left
                    anchors.leftMargin: timeText.contentWidth + 1
                    color: root.timeColor
                    font.features: Theme.numericFeatures
                    font.pixelSize: 17
                    font.weight: Font.Light
                    text: "." + root.tenths % 10
                    visible: root.duration > 0
                }
                TapHandler {
                    id: timeTap

                    onTapped: root.toggleTimeMode()
                }
            }

            // The tempo change and the range of the tempo fader (a fraction:
            // 0.08 = 8 %) in a red badge; white, not red, when the tempo is off 0
            Item {
                id: tempoBlock

                // In the middle of the room between the time (which keeps room
                // for "-12:31.2") and the BPM box, or next to the box when there is none
                height: parent.height
                width: Math.max(tempoValue.width, 88)
                x: Math.min(timeBlock.x + 108 + (bpmBox.x - timeBlock.x - 108 - width) / 2, bpmBox.x - 10 - width)

                Skin.StageText {
                    color: Theme.stageLabel
                    font.letterSpacing: 0.3
                    font.pixelSize: 10
                    font.weight: Theme.weightLabel
                    text: "TEMPO"
                    y: 1
                }
                Rectangle {
                    anchors.right: parent.right
                    color: Theme.stageRed
                    height: 13
                    visible: rateRangeControl.value > 0
                    width: rangeText.implicitWidth + 8
                    y: 1

                    Skin.StageText {
                        id: rangeText

                        anchors.centerIn: parent
                        color: Theme.white
                        font.pixelSize: 10
                        font.weight: Theme.weightLabel
                        text: Math.round(rateRangeControl.value * 1000) / 10 + "%"
                    }
                }
                Row {
                    id: tempoValue

                    y: 38 - tempoDigits.baselineOffset

                    Skin.StageText {
                        id: tempoDigits

                        color: Theme.white
                        font.features: Theme.numericFeatures
                        font.pixelSize: 22
                        font.weight: Font.Light
                        text: {
                            // The sign after the rounding: no "-0.00%"
                            const rounded = Math.round(root.tempo * 100) / 100;
                            return (rounded < 0 ? "-" : "+") + Math.abs(rounded).toFixed(2);
                        }
                    }
                    Skin.StageText {
                        anchors.baseline: tempoDigits.baseline
                        color: Theme.white
                        font.pixelSize: 14
                        font.weight: Font.Light
                        text: "%"
                    }
                }
            }

            // The BPM box: orange while the deck is the leader of the sync, with
            // the MASTER tag; the decimal and the "?" of an unchecked grid small
            Rectangle {
                id: bpmBox

                anchors.right: parent.right
                border.color: root.leader ? Theme.stageOrange : Theme.white
                border.width: 1
                color: "transparent"
                height: 42
                width: Math.max(74, bpmDigits.width + 14)
                y: 1

                Skin.StageText {
                    color: Theme.white
                    font.letterSpacing: 0.3
                    font.pixelSize: 9
                    font.weight: Theme.weightLabel
                    text: "BPM"
                    x: 4
                    y: 1
                }
                Rectangle {
                    anchors.right: parent.right
                    anchors.rightMargin: 1
                    anchors.top: parent.top
                    anchors.topMargin: 1
                    color: Theme.stageOrange
                    height: 12
                    visible: root.leader
                    width: masterText.implicitWidth + 8

                    Skin.StageText {
                        id: masterText

                        anchors.centerIn: parent
                        color: Theme.stageBlack
                        font.letterSpacing: 0.3
                        font.pixelSize: 9
                        font.weight: Theme.weightLabel
                        text: "MASTER"
                    }
                }
                Row {
                    id: bpmDigits

                    anchors.horizontalCenter: parent.horizontalCenter
                    y: 36 - bpmInt.baselineOffset

                    Skin.StageText {
                        id: bpmInt

                        color: root.leader ? Theme.stageOrange : Theme.white
                        font.features: Theme.numericFeatures
                        font.pixelSize: 30
                        font.weight: Font.Light
                        text: root.displayBpm > 0 ? root.displayBpm.toFixed(1).split(".")[0] : "-"
                    }
                    Skin.StageText {
                        anchors.baseline: bpmInt.baseline
                        color: bpmInt.color
                        font.features: Theme.numericFeatures
                        font.pixelSize: 20
                        font.weight: Font.Light
                        text: root.displayBpm > 0 ? "." + root.displayBpm.toFixed(1).split(".")[1] : ""
                    }
                    Skin.StageText {
                        anchors.baseline: bpmInt.baseline
                        color: Theme.stageLabel
                        font.pixelSize: 14
                        text: "?"
                        visible: root.displayBpm > 0 && root.unsure
                    }
                }
            }
        }

        // The overview of the whole track
        Rectangle {
            id: overview

            color: Theme.stageBlack
            height: root.overviewHeight
            width: root.stripWidth
            x: root.stripX
            y: root.overviewY

            Skin.WaveformOverview {
                anchors.fill: parent
                group: root.group
            }
        }
        // The progress bar: gray, with the lit part from the start to the play
        // point (the time played) or from the play point to the end (the time
        // left); it flashes near the end of a track that plays
        Rectangle {
            id: progress

            color: root.unlitColor
            height: root.barHeight
            width: root.stripWidth
            x: root.stripX
            y: root.barY

            Rectangle {
                color: root.litColor
                height: parent.height
                visible: !root.barOff && root.duration > 0
                width: root.showRemaining ? parent.width - root.playX : root.playX
                x: root.showRemaining ? root.playX : 0
            }
        }
        // Phrases of the track, or its scale when it has none
        Skin.StagePhraseStrip {
            duration: root.duration
            height: root.stripHeight
            phrases: marks.phrases
            width: root.stripWidth
            x: root.stripX
            y: root.stripY
        }
        // The play point goes on over the bar and the strip
        Rectangle {
            color: root.litColor
            height: root.barHeight + 1 + root.stripHeight + 1
            visible: root.duration > 0
            width: 1
            x: root.stripX + root.playX
            y: root.barY - 1
        }
    }
}
