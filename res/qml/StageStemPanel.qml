import "." as Skin
import Mixxx 1.0 as Mixxx
import QtQuick 2.12
import "Theme"

// Interface profile "Stage": the stem mode of the DDJ-FLX4 on a deck panel, the same
// message the deck bar of the other interfaces gives (same controls, same words): while
// SMART CFX is held (or locked, a Dashboard setting) the EQ knobs drive the stems, and
// the panel says so over the numbers of the deck: the mode (HOLD or LOCKED), the volume
// of each knob in % (0 = silent, 100 = normal, up to 200) with a bar and a tick at 100,
// the EQ warning; or, when the track has no usable stems, NO STEMS (the knobs stay the
// EQ) or SEPARATING n% (the knobs wait). A touch on it stays on it, so that it does not
// reach what is under it. Nothing is drawn when the stem mode is off.
Rectangle {
    id: root

    // The deck, e.g. "[Channel1]"
    required property string group
    // Real stems, or instant stems already computed at the play position
    readonly property bool hasStems: stemCountControl.value > 0 && stemsReadyControl.value > 0
    readonly property bool separating: stemProgressControl.value >= 0 && stemProgressControl.value < 1
    readonly property bool locked: stemLockControl.value > 0

    border.color: hasStems ? Theme.stageBlue : Theme.stageOrange
    border.width: 1
    color: hasStems ? "#0b2231" : "#2a1d08"
    visible: stemModeControl.value > 0 && trackLoadedControl.value != 0
    z: 20

    // The overlay covers controls (the tempo range): a touch on it must not reach them unseen
    MouseArea {
        anchors.fill: parent
    }
    // The volume of each stem, live: 0 = silent, 100 = normal, more = amplified (up to 200)
    Skin.StemLevels {
        id: stemLevels

        group: root.group
    }
    Skin.EqWarning {
        id: eqWarning

        group: root.group
    }
    // With stems: the mode on the left, then one cell per knob (HIGH, MID and LOW knobs, in the
    // order of the knobs of the controller): the name small, the volume big, a bar with a tick at 100
    Row {
        anchors.fill: parent
        anchors.leftMargin: 4
        anchors.rightMargin: 4
        visible: root.hasStems

        Column {
            anchors.verticalCenter: parent.verticalCenter
            spacing: 1
            width: 56

            Skin.StageText {
                color: "#9fe6ff"
                font.pixelSize: 12
                font.weight: Theme.weightStrong
                horizontalAlignment: Text.AlignHCenter
                text: qsTr("STEMS")
                width: parent.width
            }
            Skin.StageText {
                color: root.locked ? "#ffd27a" : "#6f8fa0"
                font.pixelSize: 10
                font.weight: root.locked ? Theme.weightStrong : Theme.weightBody
                horizontalAlignment: Text.AlignHCenter
                text: root.locked ? qsTr("LOCKED") : qsTr("HOLD")
                width: parent.width
            }
            // Stems in use and the EQ not flat
            Skin.StageText {
                color: "#ff9a3c"
                font.pixelSize: 10
                font.weight: Theme.weightStrong
                horizontalAlignment: Text.AlignHCenter
                opacity: eqWarning.lit ? 1 : 0.25
                text: eqWarning.text
                visible: eqWarning.text !== ""
                width: parent.width
            }
        }
        Repeater {
            model: [
                {
                    name: qsTr("VOCALS"),
                    percent: stemLevels.vocalsPercent
                },
                {
                    name: qsTr("MELODY"),
                    percent: stemLevels.melodyPercent
                },
                {
                    name: qsTr("DRUMS"),
                    percent: stemLevels.drumsPercent
                }
            ]

            delegate: Item {
                id: stemCell

                required property var modelData
                readonly property color levelColor: stemLevels.colorFor(percent)
                readonly property int percent: modelData.percent

                height: parent.height
                width: (parent.width - 56) / 3

                Column {
                    anchors.centerIn: parent
                    spacing: 1
                    width: parent.width - 8

                    Skin.StageText {
                        color: "#8fb3c4"
                        font.pixelSize: 10
                        horizontalAlignment: Text.AlignHCenter
                        text: stemCell.modelData.name
                        width: parent.width
                    }
                    Skin.StageText {
                        color: stemCell.levelColor
                        font.features: Theme.numericFeatures
                        font.pixelSize: 20
                        font.weight: Theme.weightStrong
                        horizontalAlignment: Text.AlignHCenter
                        text: stemCell.percent
                        width: parent.width
                    }
                    // 0 .. 200, the tick in the middle is the normal volume (100)
                    Item {
                        height: 4
                        width: parent.width

                        Rectangle {
                            anchors.fill: parent
                            color: Qt.rgba(1, 1, 1, 0.16)
                        }
                        Rectangle {
                            color: stemCell.levelColor
                            height: parent.height
                            width: parent.width * Math.min(200, stemCell.percent) / 200
                        }
                        Rectangle {
                            color: Qt.rgba(1, 1, 1, 0.75)
                            height: parent.height + 2
                            width: 1
                            x: parent.width / 2 - 0.5
                            y: -1
                        }
                    }
                }
            }
        }
    }
    // Without usable stems: the knobs keep working as the EQ, and it says so in two lines
    Column {
        anchors.centerIn: parent
        spacing: 1
        visible: !root.hasStems
        width: parent.width - 8

        Skin.StageText {
            color: "#ffd27a"
            font.pixelSize: 16
            font.weight: Theme.weightStrong
            horizontalAlignment: Text.AlignHCenter
            text: root.separating ? qsTr("SEPARATING %1%").arg(Math.floor(Math.max(0, stemProgressControl.value) * 100)) : qsTr("NO STEMS")
            width: parent.width
        }
        Skin.StageText {
            color: "#c9a25a"
            font.pixelSize: 11
            horizontalAlignment: Text.AlignHCenter
            text: root.separating ? qsTr("knobs wait until ready") : qsTr("knobs = EQ")
            width: parent.width
        }
    }
    Mixxx.ControlProxy {
        id: trackLoadedControl

        group: root.group
        key: "track_loaded"
    }
    Mixxx.ControlProxy {
        id: stemModeControl

        group: "[Skin]"
        key: "stem_mode"
    }
    // SMART CFX as a switch (Dashboard): the mode stays on, the panel says so
    Mixxx.ControlProxy {
        id: stemLockControl

        group: "[Skin]"
        key: "stem_lock"
    }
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
    Mixxx.ControlProxy {
        id: stemProgressControl

        group: root.group
        key: "stem_progress"
    }
}
