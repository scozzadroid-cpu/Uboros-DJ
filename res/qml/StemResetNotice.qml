import Mixxx 1.0 as Mixxx
import QtQuick
import "Theme"

// "STEMS OFF" for a moment after the double press of SMART CFX on the DDJ-FLX4 (all the
// stems go back to full volume and the mode stays as it was). The script bumps
// [Skin],stem_reset_notice (a new number each time) at every double press. The notice shows
// while the stem mode is off, for about 1.8 s from the moment it appears, and it is gone at
// once when SMART CFX is pressed again: the usual stem message takes its place. A bump that
// was never shown (mode on) is forgotten after 4 s. It takes no touches and draws nothing
// otherwise.
Rectangle {
    id: root

    // The bumped number was seen and has not been shown for its time yet
    property bool pending: false
    readonly property bool shown: pending && stemMode.value <= 0

    border.color: Theme.accentColor
    border.width: 1
    color: Theme.cardColor
    implicitHeight: label.implicitHeight + 8
    implicitWidth: label.implicitWidth + 20
    radius: Theme.radiusMedium
    visible: shown

    onShownChanged: {
        if (shown)
            hideTimer.restart();
        else
            hideTimer.stop();
    }

    Text {
        id: label

        anchors.centerIn: parent
        color: Theme.white
        font.family: Theme.fontFamily
        font.pixelSize: 15
        font.weight: Theme.weightStrong
        text: qsTr("STEMS OFF")
    }
    Timer {
        id: hideTimer

        interval: 1800

        onTriggered: root.pending = false
    }
    Timer {
        id: expireTimer

        interval: 4000

        onTriggered: root.pending = false
    }
    Mixxx.ControlProxy {
        group: "[Skin]"
        key: "stem_reset_notice"

        onValueChanged: {
            if (value > 0) {
                root.pending = true;
                expireTimer.restart();
            }
        }
    }
    Mixxx.ControlProxy {
        id: stemMode

        group: "[Skin]"
        key: "stem_mode"

        onValueChanged: {
            // SMART CFX pressed again: the usual stem message, not this one
            if (value > 0)
                root.pending = false;
        }
    }
}
