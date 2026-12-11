import "." as Skin
import Mixxx 1.0 as Mixxx
import QtQuick 2.12
import "Library/Harmony.js" as Harmony
import "Theme"

// Interface profile "Stage", key page of the right panel: for each deck its
// key, the buttons that shift it by one or two semitones, the one in the middle
// that takes the shift away and the KEY SYNC switch (the deck follows the key of
// the other one). The middle button does what a long press on the key of the
// deck bar of the other profiles does: KEY SYNC off and the shift gone.
Item {
    id: root

    readonly property int topMargin: 4
    readonly property int deckGap: 4
    readonly property int bandHeight: 15
    readonly property int rowGap: 2
    // A deck block: its band, the key row and the five buttons. The buttons take
    // what the key row (28 dp at least, it holds the SYNC switch) leaves
    readonly property int blockHeight: Math.floor((root.height - root.topMargin - 2 - root.deckGap) / 2)
    readonly property int buttonsHeight: Math.max(28, Math.min(46, Math.min(root.blockHeight - root.bandHeight - root.rowGap - 28, Math.round(root.blockHeight * 0.42))))
    readonly property int keyRowHeight: root.blockHeight - root.bandHeight - root.rowGap - root.buttonsHeight

    // The name of a Mixxx ChromaticKey (1..12 = C..B major, 13..24 = C..B
    // minor), spelled as on the Camelot wheel
    function keyName(value) {
        return Harmony.traditionalText(value) || "--";
    }

    Rectangle {
        anchors.fill: parent
        color: Theme.stageRow
    }
    Column {
        anchors.left: parent.left
        anchors.leftMargin: 6
        anchors.right: parent.right
        anchors.rightMargin: 6
        anchors.top: parent.top
        anchors.topMargin: root.topMargin
        spacing: root.deckGap

        Repeater {
            model: ["[Channel1]", "[Channel2]"]

            Item {
                id: block

                required property string modelData
                readonly property color deckColor: Theme.deckColor(block.modelData)
                readonly property int shiftSteps: Math.round(pitchAdjustControl.value)
                readonly property var camelot: Harmony.fromChromaticKey(keyControl.value)
                // What a shift of that many semitones does to the pitch, in %
                readonly property real shiftPercent: (Math.pow(2, block.shiftSteps / 12) - 1) * 100

                function shiftBy(steps) {
                    pitchAdjustControl.value = Math.max(-6, Math.min(6, Math.round(pitchAdjustControl.value) + steps));
                }
                function resetKey() {
                    keySyncControl.value = 0;
                    resetKeyControl.value = 1;
                    resetKeyControl.value = 0;
                }

                height: root.blockHeight
                width: parent.width

                Mixxx.ControlProxy {
                    id: keyControl

                    group: block.modelData
                    key: "key"
                }
                Mixxx.ControlProxy {
                    id: pitchAdjustControl

                    group: block.modelData
                    key: "pitch_adjust"
                }
                Mixxx.ControlProxy {
                    id: keySyncControl

                    group: block.modelData
                    key: "key_sync_enabled"
                }
                Mixxx.ControlProxy {
                    id: resetKeyControl

                    group: block.modelData
                    key: "reset_key"
                }
                // Key Sync was refused a moment ago (no key on this track or on the
                // other ones): the switch goes back off and says why for a while
                Mixxx.ControlProxy {
                    id: keySyncRefusedControl

                    group: block.modelData
                    key: "key_sync_refused"
                }
                // The deck: a band like the one over a deck of the player, the
                // color of the deck in a thin line at its foot
                Rectangle {
                    id: band

                    color: Theme.stageTab
                    height: root.bandHeight
                    width: parent.width

                    Skin.StageText {
                        anchors.horizontalCenter: parent.horizontalCenter
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.verticalCenterOffset: -1
                        color: Theme.stageLabel
                        font.letterSpacing: Theme.capsLetterSpacing
                        font.pixelSize: 10
                        font.weight: Theme.weightLabel
                        text: "DECK " + block.modelData.replace(/\D/g, "")
                    }
                    Rectangle {
                        anchors.bottom: parent.bottom
                        color: block.deckColor
                        height: 2
                        width: parent.width
                    }
                }
                // The key and its shift, KEY SYNC at the right
                Item {
                    id: keyRow

                    anchors.top: band.bottom
                    height: root.keyRowHeight
                    width: parent.width

                    Rectangle {
                        anchors.fill: parent
                        color: Theme.stageBlack
                    }
                    Skin.StageRightReadout {
                        anchors.left: parent.left
                        anchors.leftMargin: 7
                        anchors.verticalCenter: parent.verticalCenter
                        unit: block.camelot ? Harmony.camelotText(keyControl.value) : ""
                        unitSize: 11
                        value: root.keyName(keyControl.value)
                        valueColor: block.camelot ? Theme.white : Theme.stageDim
                        valueSize: Math.max(8, Math.min(30, root.keyRowHeight - 2))
                    }
                    // The shift in semitones and what it makes in %
                    Column {
                        anchors.right: syncButton.left
                        anchors.rightMargin: 6
                        anchors.verticalCenter: parent.verticalCenter

                        Skin.StageText {
                            anchors.right: parent.right
                            color: block.shiftSteps !== 0 ? Theme.stageOrange : Theme.stageDim
                            font.features: Theme.numericFeatures
                            font.pixelSize: 15
                            font.weight: Theme.weightLabel
                            lineHeight: 15
                            lineHeightMode: Text.FixedHeight
                            text: block.shiftSteps === 0 ? "0" : (block.shiftSteps > 0 ? "+" : "−") + Math.abs(block.shiftSteps)
                        }
                        Skin.StageText {
                            anchors.right: parent.right
                            color: Theme.stageLabel
                            font.features: Theme.numericFeatures
                            font.pixelSize: 9
                            lineHeight: 10
                            lineHeightMode: Text.FixedHeight
                            text: block.shiftSteps === 0 ? "" : (block.shiftPercent > 0 ? "+" : "−") + Math.abs(block.shiftPercent).toFixed(1) + "%"
                        }
                    }
                    Skin.StageRightButton {
                        id: syncButton

                        anchors.right: parent.right
                        fillColor: keySyncRefusedControl.value > 0 ? Theme.stageRed : Theme.stageTab2
                        height: parent.height
                        highlight: keySyncControl.value > 0
                        pixelSize: 11
                        text: keySyncRefusedControl.value > 0 ? "NO KEY" : "SYNC"
                        textColor: keySyncRefusedControl.value > 0 ? Theme.white : Theme.stageLabel
                        width: 48

                        onPressed: keySyncControl.value = keySyncControl.value > 0 ? 0 : 1
                    }
                }
                // −2 −1 0 +1 +2: the 0 takes the shift away. The five cells share the
                // width, the 1 dp inset of each button comes out beyond the edges
                // so that the buttons end where the rows above end
                Item {
                    anchors.top: keyRow.bottom
                    anchors.topMargin: root.rowGap
                    height: root.buttonsHeight
                    width: parent.width

                    Repeater {
                        model: [-2, -1, 0, 1, 2]

                        Skin.StageRightButton {
                            id: shiftButton

                            required property int index
                            required property int modelData

                            // The reset stands out: lighter, orange while there is a shift to take away
                            fillColor: shiftButton.modelData === 0 ? Theme.stageTab : Theme.stageTab2
                            height: parent.height
                            pixelSize: 15
                            text: shiftButton.modelData === 0 ? "0" : (shiftButton.modelData > 0 ? "+" : "−") + Math.abs(shiftButton.modelData)
                            textColor: shiftButton.modelData === 0 && block.shiftSteps !== 0 ? Theme.stageOrange : Theme.white
                            width: Math.round((shiftButton.index + 1) * (block.width + 2) / 5) - Math.round(shiftButton.index * (block.width + 2) / 5)
                            x: Math.round(shiftButton.index * (block.width + 2) / 5) - 1

                            onClicked: shiftButton.modelData === 0 ? block.resetKey() : block.shiftBy(shiftButton.modelData)
                        }
                    }
                }
            }
        }
    }
}
