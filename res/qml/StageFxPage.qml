import "." as Skin
import Mixxx 1.0 as Mixxx
import QtQuick 2.12
import QtQuick.Controls.Basic
import "Theme"

// Interface profile "Stage", effects page of the right panel, laid out like the
// BEAT FX column of the screen of a stand-alone DJ player. The focused effect of
// unit 1 (the one the BEAT FX of the toolbar and the controller work on) is the
// big blue box with its name: a tap switches it on or off, the arrows at its
// sides load the previous or next effect, a long press lists them all. Under it
// the decks the unit works on (CH SELECT), the META knob of the effect, the tempo
// the effect follows (the leader's, else the deck that plays) with the length of
// a beat in milliseconds, and the MIX of the unit.
Item {
    id: root

    readonly property string unitGroup: "[EffectRack1_EffectUnit1]"
    // 0 = none focused: the first one, like BeatFxIndicator
    readonly property int effectNumber: Math.max(1, Math.min(3, Math.round(focusedControl.value)))
    readonly property string slotGroup: "[EffectRack1_EffectUnit1_Effect" + root.effectNumber + "]"
    readonly property var slot: Mixxx.EffectsManager.getEffectSlot(1, root.effectNumber)
    readonly property bool effectOn: enabledControl.value > 0
    readonly property string effectName: {
        const id = root.slot ? root.slot.effectId : "";
        if (!id)
            return "No effect";
        const model = Mixxx.EffectsManager.visibleEffectsModel;
        for (let i = 0; model && i < model.rowCount(); i++) {
            const entry = model.get(i);
            if (entry && entry.effectId === id)
                return entry.display;
        }
        const last = id.split(/[.#\/]/).pop();
        return last.charAt(0).toUpperCase() + last.slice(1);
    }
    // The tempo: the leader's, else the deck that plays (the first when both or
    // none do)
    readonly property var tempoDeck: deck1.leader ? deck1 : (deck2.leader ? deck2 : (!deck1.playing && deck2.playing ? deck2 : deck1))
    readonly property real bpm: root.tempoDeck.bpm
    // One beat in milliseconds
    readonly property int beatMs: root.bpm > 0 ? Math.round(60000 / root.bpm) : 0

    // The page is about 154 dp tall on the phone (a 392 dp window) and 150 on the
    // smallest window Stage is used in (388 dp): there the small labels over the
    // channel row go and the blocks shrink; a bigger screen has them
    readonly property bool roomy: root.height >= 166
    readonly property int topMargin: 4
    readonly property int bottomMargin: 3
    // A taller panel (a bigger screen) makes the blocks taller up to a third
    readonly property real grow: root.roomy ? Math.min(1.35, Math.max(1, (root.height - root.topMargin - root.bottomMargin - 15) / 155)) : 1
    readonly property int nameHeight: Math.round((root.roomy ? 34 : 30) * root.grow)
    readonly property int labelHeight: root.roomy ? 11 : 0
    readonly property int controlsHeight: Math.round((root.roomy ? 30 : 28) * root.grow)
    readonly property int bpmHeight: Math.round((root.roomy ? 35 : 30) * root.grow)
    readonly property int beatHeight: Math.round((root.roomy ? 22 : 20) * root.grow)
    readonly property int mixHeight: Math.round((root.roomy ? 24 : 22) * root.grow)
    // The blocks are spread over the height, 2 to 5 dp apart
    readonly property int gap: {
        const blocks = root.nameHeight + root.labelHeight + root.controlsHeight + root.bpmHeight + root.beatHeight + root.mixHeight;
        const gaps = root.roomy ? 5 : 4;
        return Math.max(2, Math.min(5, Math.floor((root.height - root.topMargin - root.bottomMargin - blocks) / gaps)));
    }
    readonly property int arrowWidth: 28

    // The next or previous effect: the push buttons of the slot (the engine
    // loads on the press and wraps around the visible list)
    function step(control) {
        control.value = 1;
        control.value = 0;
    }

    Mixxx.ControlProxy {
        id: focusedControl

        group: root.unitGroup
        key: "focused_effect"
    }
    Mixxx.ControlProxy {
        id: enabledControl

        group: root.slotGroup
        key: "enabled"
    }
    Mixxx.ControlProxy {
        id: nextControl

        group: root.slotGroup
        key: "next_effect"
    }
    Mixxx.ControlProxy {
        id: prevControl

        group: root.slotGroup
        key: "prev_effect"
    }
    Mixxx.ControlProxy {
        id: mixControl

        group: root.unitGroup
        key: "mix"
    }
    Skin.StageRightBpm {
        id: deck1

        group: "[Channel1]"
    }
    Skin.StageRightBpm {
        id: deck2

        group: "[Channel2]"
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
        spacing: root.gap

        // The effect: lit blue while it is on
        Rectangle {
            id: nameBox

            color: root.effectOn ? Theme.stageBlue : Theme.stageTab2
            height: root.nameHeight
            width: parent.width

            Skin.StageText {
                anchors.left: parent.left
                font.pixelSize: 24
                font.weight: Font.Light
                height: parent.height
                horizontalAlignment: Text.AlignHCenter
                color: root.effectOn ? Theme.white : Theme.stageLabel
                opacity: 0.75
                text: "‹"
                verticalAlignment: Text.AlignVCenter
                width: root.arrowWidth
            }
            Skin.StageText {
                anchors.right: parent.right
                color: root.effectOn ? Theme.white : Theme.stageLabel
                font.pixelSize: 24
                font.weight: Font.Light
                height: parent.height
                horizontalAlignment: Text.AlignHCenter
                opacity: 0.75
                text: "›"
                verticalAlignment: Text.AlignVCenter
                width: root.arrowWidth
            }
            // 26 px; a long name shrinks and, if need be, goes over two lines
            Skin.StageText {
                anchors.bottom: parent.bottom
                anchors.left: parent.left
                anchors.leftMargin: root.arrowWidth
                anchors.right: parent.right
                anchors.rightMargin: root.arrowWidth
                anchors.top: parent.top
                color: !root.slot || !root.slot.effectId ? Theme.stageDim : (root.effectOn ? Theme.white : Theme.stageLabel)
                elide: Text.ElideRight
                font.capitalization: Font.AllUppercase
                font.pixelSize: Math.round(26 * root.grow)
                font.weight: Font.Light
                fontSizeMode: Text.Fit
                horizontalAlignment: Text.AlignHCenter
                lineHeight: 0.9
                maximumLineCount: 2
                minimumPixelSize: 11
                text: root.effectName
                verticalAlignment: Text.AlignVCenter
                wrapMode: Text.WordWrap
            }
            // A tap switches the effect on or off, a long press lists the effects.
            // A touch lightens what it presses
            MouseArea {
                anchors.bottom: parent.bottom
                anchors.left: parent.left
                anchors.leftMargin: root.arrowWidth
                anchors.right: parent.right
                anchors.rightMargin: root.arrowWidth
                anchors.top: parent.top

                onClicked: enabledControl.value = enabledControl.value > 0 ? 0 : 1
                onPressAndHold: {
                    effectPopup.open();
                }

                Rectangle {
                    anchors.fill: parent
                    color: Theme.white
                    opacity: parent.pressed ? 0.16 : 0
                }
            }
            MouseArea {
                anchors.bottom: parent.bottom
                anchors.left: parent.left
                anchors.top: parent.top
                width: root.arrowWidth

                onClicked: root.step(prevControl)

                Rectangle {
                    anchors.fill: parent
                    color: Theme.white
                    opacity: parent.pressed ? 0.16 : 0
                }
            }
            MouseArea {
                anchors.bottom: parent.bottom
                anchors.right: parent.right
                anchors.top: parent.top
                width: root.arrowWidth

                onClicked: root.step(nextControl)

                Rectangle {
                    anchors.fill: parent
                    color: Theme.white
                    opacity: parent.pressed ? 0.16 : 0
                }
            }
        }
        // The names of what is under them
        Item {
            height: root.labelHeight
            visible: root.roomy
            width: parent.width

            Skin.StageText {
                color: Theme.stageLabel
                font.letterSpacing: Theme.capsLetterSpacing
                font.pixelSize: 9
                font.weight: Theme.weightLabel
                height: parent.height
                horizontalAlignment: Text.AlignHCenter
                text: "CH SELECT"
                verticalAlignment: Text.AlignVCenter
                width: parent.width - root.controlsHeight - 4
            }
            Skin.StageText {
                anchors.right: parent.right
                color: Theme.stageLabel
                font.letterSpacing: Theme.capsLetterSpacing
                font.pixelSize: 9
                font.weight: Theme.weightLabel
                horizontalAlignment: Text.AlignHCenter
                text: "META"
                verticalAlignment: Text.AlignVCenter
                width: root.controlsHeight
            }
        }
        // The decks the unit works on, and the META knob of the effect
        Item {
            id: controls

            height: root.controlsHeight
            width: parent.width

            Row {
                anchors.left: parent.left
                height: parent.height
                width: parent.width - root.controlsHeight - 4

                Repeater {
                    model: ["[Channel1]", "[Channel2]"]

                    Skin.StageRightButton {
                        id: channel

                        required property string modelData

                        height: parent.height
                        highlight: channelControl.value > 0
                        // "1" and "2" under their label; without it CH 1 and CH 2
                        pixelSize: root.roomy ? Math.round(18 * root.grow) : 14
                        text: (root.roomy ? "" : "CH ") + (channel.modelData === "[Channel1]" ? "1" : "2")
                        weight: root.roomy ? Font.Light : Theme.weightLabel
                        width: Math.floor(parent.width / 2)

                        onPressed: channelControl.value = channelControl.value > 0 ? 0 : 1

                        Mixxx.ControlProxy {
                            id: channelControl

                            group: root.unitGroup
                            key: "group_" + channel.modelData + "_enable"
                        }
                    }
                }
            }
            Skin.ControlMiniKnob {
                anchors.right: parent.right
                arcStart: Knob.ArcStart.Minimum
                color: Theme.stageOrange
                group: root.slotGroup
                height: root.controlsHeight
                key: "meta"
                width: root.controlsHeight
            }
        }
        // The tempo, in a black box
        Rectangle {
            color: Theme.stageBlack
            height: root.bpmHeight
            width: parent.width

            Skin.StageRightReadout {
                anchors.centerIn: parent
                unit: "BPM"
                value: root.bpm > 0 ? root.bpm.toFixed(1) : "--"
                valueSize: Math.round(root.bpmHeight * 0.94)
            }
        }
        // One beat of that tempo in milliseconds
        Rectangle {
            color: Theme.stageBlack
            height: root.beatHeight
            width: parent.width

            Skin.StageRightReadout {
                anchors.left: parent.left
                anchors.leftMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                unit: "msec"
                value: root.beatMs > 0 ? String(root.beatMs) : "--"
                valueSize: root.beatHeight - 2
            }
            Skin.StageRightReadout {
                anchors.right: parent.right
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                unit: "BEAT"
                value: "1"
                valueSize: root.beatHeight - 2
            }
        }
        // MIX: a bar that follows the finger
        Item {
            height: root.mixHeight
            width: parent.width

            // The label and the value sit on the bar, on one baseline
            Skin.StageText {
                id: mixLabel

                color: Theme.stageLabel
                font.letterSpacing: Theme.capsLetterSpacing
                font.pixelSize: 9
                font.weight: Theme.weightLabel
                text: "MIX"
                y: mixValue.y + mixValue.baselineOffset - mixLabel.baselineOffset
            }
            Skin.StageText {
                id: mixValue

                anchors.bottom: track.top
                anchors.bottomMargin: 1
                anchors.right: parent.right
                color: Theme.white
                font.features: Theme.numericFeatures
                font.pixelSize: 11
                font.weight: Theme.weightLabel
                text: Math.round(mixControl.parameter * 100) + "%"
            }
            Rectangle {
                id: track

                anchors.bottom: parent.bottom
                color: Theme.stageTab2
                height: 6
                width: parent.width

                Rectangle {
                    color: Theme.stageBlue
                    height: parent.height
                    width: parent.width * mixControl.parameter
                }
            }
            // The touch area runs a little past the bar
            MouseArea {
                anchors.fill: parent
                anchors.margins: -3

                function follow(mouse) {
                    const at = mapToItem(track, mouse.x, mouse.y);
                    mixControl.parameter = Math.max(0, Math.min(1, at.x / track.width));
                }

                onPositionChanged: mouse => follow(mouse)
                onPressed: mouse => follow(mouse)
            }
        }
    }
    // Every effect the unit can load, at a long press of the name
    Popup {
        id: effectPopup

        closePolicy: Popup.CloseOnPressOutside | Popup.CloseOnEscape
        height: Math.min(root.height, 8 * effectList.rowHeight + 2)
        modal: false
        padding: 1
        width: root.width
        x: 0
        y: 0

        background: Rectangle {
            border.color: Theme.stageTab
            border.width: 1
            color: Theme.stageBlack
        }
        contentItem: Skin.StageRightEffectList {
            id: effectList

            currentId: root.slot ? root.slot.effectId : ""

            onPicked: effectId => {
                if (root.slot && root.slot.effectId !== effectId)
                    root.slot.effectId = effectId;
                effectPopup.close();
            }
        }

        onOpened: effectList.showCurrent()
    }
}
