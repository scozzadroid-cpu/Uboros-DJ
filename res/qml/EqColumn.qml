import "." as Skin
import QtQuick 2.12
import QtQuick.Shapes 1.12
import QtQuick.Layouts
import Mixxx 1.0 as Mixxx
import "Theme"

Column {
    id: root

    required property string group
    property var player: Mixxx.PlayerManager.getPlayer(root.group)
    readonly property var currentTrack: root.player ? root.player.currentTrack : null
    // Nearly every track counts as a stem track here (instant stems), also when nobody
    // asked for them: the EQ stays the default, the stem knobs come with the button
    // below, and only while there are stems to hear at the play position
    readonly property bool stemsUsable: stemCountControl.value > 0 && stemsReadyControl.value > 0
    property bool stemsWanted: false
    readonly property bool showStems: stemsWanted && stemsUsable

    Mixxx.ControlProxy {
        id: stemCountControl

        group: root.group
        key: "stem_count"
    }

    Mixxx.ControlProxy {
        id: stemsReadyControl

        group: root.group
        key: "stems_ready"
    }

    function stemGroup(group, index) {
        return `${group.substr(0, group.length-1)}_Stem${index + 1}]`
    }

    // Both columns have the same size: the mixer does not move when they swap
    Item {
        width: 56
        // The name of the filter hangs under its knob
        height: eq.height + 8

        Column {
            id: stem

            spacing: 4
            visible: root.showStems

            Repeater {
                model: root.currentTrack ? root.currentTrack.stemsModel : null

                // Like the EQ knobs, in the color of the stem: volume, and the dot mutes it
                Skin.EqKnob {
                    id: stemKnob

                    required property int index
                    required property string label
                    required property var model

                    // The silent third slot of a 3-stem file has no label
                    visible: label !== ""
                    statusKey: "mute"
                    knob.group: root.stemGroup(root.group, index)
                    knob.key: "volume"
                    knob.arcStart: 0
                    knob.color: model.color
                    knob.opacity: stemMute.value > 0 ? 0.4 : 1

                    Mixxx.ControlProxy {
                        id: stemMute

                        group: root.stemGroup(root.group, stemKnob.index)
                        key: "mute"
                    }
                    Text {
                        anchors.bottom: parent.bottom
                        anchors.left: parent.left
                        anchors.leftMargin: 13
                        anchors.right: parent.right
                        anchors.rightMargin: 2
                        color: Theme.white
                        font.family: Theme.fontFamily
                        font.pixelSize: 9
                        fontSizeMode: Text.HorizontalFit
                        horizontalAlignment: Text.AlignHCenter
                        minimumPixelSize: 6
                        text: stemKnob.label.replace(" + ", "+")
                    }
                }
            }
        }
        Column {
            id: eq

            spacing: 4
            visible: !root.showStems

            Skin.EqKnob {
                statusKey: "button_parameter3"
                knob.group: "[EqualizerRack1_" + root.group + "_Effect1]"
                knob.key: "parameter3"
                knob.color: Theme.eqHighColor
            }

            Skin.EqKnob {
                statusKey: "button_parameter2"
                knob.group: "[EqualizerRack1_" + root.group + "_Effect1]"
                knob.key: "parameter2"
                knob.color: Theme.eqMidColor
            }

            Skin.EqKnob {
                knob.group: "[EqualizerRack1_" + root.group + "_Effect1]"
                knob.key: "parameter1"
                statusKey: "button_parameter1"
                knob.color: Theme.eqLowColor
            }

            Skin.QuickFxKnob {
                group: "[QuickEffectRack1_" + root.group + "]"
                knob.arcStyle: ShapePath.DashLine
                knob.arcStylePattern: [2, 2]
                knob.color: Theme.eqFxColor
            }
        }
    }

    Row {
        Skin.OrientationToggleButton {
            width: stemsButton.visible ? 28 : 56
            group: root.group
            key: "orientation"
            color: Theme.crossfaderOrientationColor
        }

        // EQ <-> stem knobs (only when the stems at the play position can be used)
        Item {
            id: stemsButton

            visible: root.stemsUsable
            width: 28
            height: 26

            Rectangle {
                anchors.fill: parent
                anchors.margins: 2
                border.color: Theme.buttonNormalColor
                border.width: 1
                color: root.stemsWanted ? Theme.buttonNormalColor : "transparent"
                radius: 4

                Text {
                    anchors.centerIn: parent
                    color: Theme.white
                    font.pixelSize: 9
                    text: root.stemsWanted ? "EQ" : "STEM"
                }
            }
            TapHandler {
                onTapped: root.stemsWanted = !root.stemsWanted
            }
        }
    }
}
