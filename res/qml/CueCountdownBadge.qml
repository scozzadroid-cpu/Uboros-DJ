import "." as Skin
import QtQuick 2.12
import "Theme"

// The countdown to the next saved cue in bars.beats (CueCountdown.qml) as a small
// badge beside the beat counter of a deck: over the overview of the minimized deck
// (Deck.qml) and of the waveform (DeckOverviewMarks.qml). Stage has it in its deck
// column. No cue ahead: nothing is shown and no room is taken.
Item {
    id: root

    required property string group
    property alias track: countdown.track

    implicitHeight: 13
    implicitWidth: badge.visible ? badge.width : 0

    Skin.CueCountdown {
        id: countdown

        group: root.group
    }
    Rectangle {
        id: badge

        color: Qt.rgba(0, 0, 0, 0.65)
        height: parent.height
        radius: 2
        visible: countdown.text !== ""
        width: label.implicitWidth + 6

        Text {
            id: label

            anchors.centerIn: parent
            color: Theme.white
            font.bold: true
            font.features: Theme.numericFeatures
            font.pixelSize: 9
            text: "Cue " + countdown.text
        }
    }
}
