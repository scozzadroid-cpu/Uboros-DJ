import Mixxx 1.0 as Mixxx
import QtQuick
import "Theme"

// "TAP 124.0 BPM" while the tempo of the deck is tapped on the controller (FLX4:
// SHIFT + channel CUE). [ChannelN],tap_tempo_bpm holds the BPM and goes back to 0
// a few seconds after the last tap (the controller script clears it); negative = the
// deck has no track BPM, so its speed did not change. It takes no touches and draws
// nothing otherwise.
Rectangle {
    id: root

    // The deck, e.g. "[Channel1]"
    required property string group

    readonly property bool applied: tapBpm.value > 0

    border.color: applied ? Theme.accentColor : Theme.yellow
    border.width: 1
    color: Theme.cardColor
    implicitHeight: label.implicitHeight + 8
    implicitWidth: label.implicitWidth + 20
    radius: Theme.radiusMedium
    visible: tapBpm.value !== 0

    Text {
        id: label

        anchors.centerIn: parent
        color: root.applied ? Theme.white : Theme.yellow
        font.family: Theme.fontFamily
        font.pixelSize: 15
        font.weight: Theme.weightStrong
        text: "TAP " + Math.abs(tapBpm.value).toFixed(1) + (root.applied ? " BPM" : " · NO BPM ON DECK")
    }

    Mixxx.ControlProxy {
        id: tapBpm

        group: root.group
        key: "tap_tempo_bpm"
    }
}
