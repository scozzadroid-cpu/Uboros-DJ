import "." as Skin
import Mixxx 1.0 as Mixxx
import QtQuick 2.12
import "Theme"

Item {
    id: root

    required property real crossfaderWidth

    // [Skin],crossfader_enabled: the horizontal fader works only when this is on (off
    // at start by default: Mixxx.Config.crossfaderOffAtStart; the FLX4 SMART FADER
    // button toggles the same control)
    Mixxx.ControlProxy {
        id: crossfaderEnabled

        group: "[Skin]"
        key: "crossfader_enabled"
    }

    implicitHeight: crossfader.height

    // On a phone there is no room for all the units: only the ones that fit whole are
    // shown (each side has the same width), instead of one cut by the edge
    readonly property real sideWidth: (root.width - root.crossfaderWidth) / 2
    function fits(unit, number) {
        return number === 1 || number * (unit.implicitWidth + 10) + 5 <= root.sideWidth;
    }

    Skin.SectionBackground {
        anchors.fill: microphoneRow
    }

    Row {
        id: microphoneRow

        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        anchors.right: crossfader.left
        layoutDirection: Qt.RightToLeft
        padding: 5
        spacing: 10

        Skin.MicrophoneUnit {
            id: mic1

            unitNumber: 1
            visible: root.fits(mic1, 1)
        }

        Skin.MicrophoneUnit {
            unitNumber: 2
            visible: root.fits(mic1, 2)
        }

        Skin.MicrophoneUnit {
            unitNumber: 3
            visible: root.fits(mic1, 3)
        }

        Skin.MicrophoneUnit {
            unitNumber: 4
            visible: root.fits(mic1, 4)
        }

        Skin.MicrophoneDuckingPanel {
            // After the four microphones
            visible: 4 * (mic1.implicitWidth + 10) + implicitWidth + 15 <= root.sideWidth
        }
    }

    Skin.SectionBackground {
        id: crossfader

        anchors.centerIn: parent
        width: root.crossfaderWidth
        height: crossfaderSlider.height + 20

        // The switch: the slider below does nothing while it is off
        Rectangle {
            id: crossfaderSwitch

            readonly property bool on: crossfaderEnabled.value > 0

            anchors.left: parent.left
            anchors.leftMargin: 6
            anchors.verticalCenter: parent.verticalCenter
            border.color: on ? Theme.accentColor : Theme.deckLineColor
            border.width: 1
            color: on ? Qt.alpha(Theme.accentColor, 0.25) : Theme.darkGray2
            height: Math.max(34, parent.height - 16)
            radius: 6
            width: 70

            Text {
                anchors.centerIn: parent
                color: crossfaderSwitch.on ? Theme.white : Theme.textMutedColor
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontSizeSmall
                font.weight: Theme.weightLabel
                horizontalAlignment: Text.AlignHCenter
                text: "X-FADE\n" + (crossfaderSwitch.on ? "ON" : "OFF")
            }
            MouseArea {
                anchors.fill: parent
                anchors.margins: -6

                onClicked: crossfaderEnabled.value = crossfaderSwitch.on ? 0 : 1
            }
        }

        Skin.ControlSlider {
            id: crossfaderSlider

            anchors.left: crossfaderSwitch.right
            anchors.right: parent.right
            opacity: crossfaderEnabled.value > 0 ? 1.0 : 0.35
            anchors.leftMargin: 10
            anchors.rightMargin: 5
            anchors.verticalCenter: parent.verticalCenter
            orientation: Qt.Horizontal
            group: "[Master]"
            key: "crossfader"
            barColor: Theme.crossfaderBarColor
            barStart: 0.5
            fg: Theme.imgCrossfaderHandle
            bg: Theme.imgCrossfaderBackground
        }
    }

    Row {
        id: auxiliaryRow

        anchors.left: crossfader.right
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.right: parent.right
        padding: 5
        spacing: 10

        Skin.AuxiliaryUnit {
            id: aux1

            layoutDirection: Qt.RightToLeft
            unitNumber: 1
            visible: root.fits(aux1, 1)
        }

        Skin.AuxiliaryUnit {
            layoutDirection: Qt.RightToLeft
            unitNumber: 2
            visible: root.fits(aux1, 2)
        }

        Skin.AuxiliaryUnit {
            layoutDirection: Qt.RightToLeft
            unitNumber: 3
            visible: root.fits(aux1, 3)
        }

        Skin.AuxiliaryUnit {
            layoutDirection: Qt.RightToLeft
            unitNumber: 4
            visible: root.fits(aux1, 4)
        }
    }
}
