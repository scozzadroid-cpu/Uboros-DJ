import "." as Skin
import Mixxx 1.0 as Mixxx
import QtQuick 2.12
import QtQuick.Controls.Basic
import "Theme"

// Interface profile "Stage", effects page of the right panel: the BEAT FX of the
// other interfaces (effect unit 1: the three effects the BEAT FX buttons of the
// DDJ-FLX4 and the BEAT FX indicator of the toolbar work on) with the same rules.
// At the top the three effects of the unit side by side (a tap picks the one
// the page and the BEAT FX buttons work on): the name of each, lit blue while it
// is on, a lighter gray for the focused one. Under them the focused effect in a
// big box: a tap switches it on or off, the arrows at its sides load the previous
// or next effect (BEAT FX SELECT), a long press lists them all. Then the decks
// the unit works on (CH SELECT), the META knob of the effect, the tempo the
// effect follows (the leader's, else the deck that plays) with the beat of the
// effect in the middle (BEAT ◀▶ as in rekordbox: a tap on its left or right half
// steps it) and its length in milliseconds, and the MIX of the unit (LEVEL/DEPTH).
//
// The rules are those of the controller script and of the indicator: one effect
// at a time (switching on one switches the others off) and a change of effect or
// of slot switches the running one off; a change of beat does not.
Item {
    id: root

    readonly property string unitGroup: "[EffectRack1_EffectUnit1]"
    // 0 = none focused: the first one, like BeatFxIndicator
    readonly property int effectNumber: Math.max(1, Math.min(3, Math.round(focusedControl.value)))
    readonly property string slotGroup: "[EffectRack1_EffectUnit1_Effect" + root.effectNumber + "]"
    readonly property var slot: Mixxx.EffectsManager.getEffectSlot(1, root.effectNumber)
    readonly property bool effectOn: enabledControl.value > 0
    readonly property string effectName: root.labelOf(root.slot ? root.slot.effectId : "")
    // The enabled switches of the three effects of the unit
    readonly property var enabledSwitches: [enabled1, enabled2, enabled3]
    // The tempo: the leader's, else the deck that plays (the first when both or
    // none do)
    readonly property var tempoDeck: deck1.leader ? deck1 : (deck2.leader ? deck2 : (!deck1.playing && deck2.playing ? deck2 : deck1))
    readonly property real bpm: root.tempoDeck.bpm
    // One beat in milliseconds
    readonly property int beatMs: root.bpm > 0 ? Math.round(60000 / root.bpm) : 0
    // BEAT ◀▶: the time of the effect in beats (0 = it has none: Reverb, Bitcrusher)
    readonly property real effectBeats: root.slot && root.slot.effectId ? beatsControl.value : 0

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
    readonly property int tabsHeight: Math.round((root.roomy ? 22 : 20) * root.grow)
    readonly property int mixHeight: Math.round((root.roomy ? 24 : 22) * root.grow)
    // The blocks are spread over the height, 2 to 5 dp apart
    readonly property int gap: {
        const blocks = root.tabsHeight + root.nameHeight + root.labelHeight + root.controlsHeight + root.bpmHeight + root.mixHeight;
        const gaps = root.roomy ? 5 : 4;
        return Math.max(2, Math.min(5, Math.floor((root.height - root.topMargin - root.bottomMargin - blocks) / gaps)));
    }
    readonly property int arrowWidth: 28

    // The name of an effect, as the list shows it ("No effect" for none)
    function labelOf(id) {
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
    // One effect at a time, like a DJM: the three effects off
    function allOff() {
        enabled1.value = 0;
        enabled2.value = 0;
        enabled3.value = 0;
    }
    // 0 = none focused: the first one, as the controller does at its first use
    function ensureFocus() {
        if (focusedControl.value < 1)
            focusedControl.value = 1;
    }
    // A tap on a tab: another of the three effects; the running one goes off
    function focusSlot(number) {
        root.allOff();
        focusedControl.value = number;
    }
    // BEAT FX ON/OFF: switching on switches the others off
    function toggleFocused() {
        root.ensureFocus();
        const turnOn = enabledControl.value <= 0;
        if (turnOn)
            root.allOff();
        enabledControl.value = turnOn ? 1 : 0;
    }
    // BEAT FX SELECT: the next or previous effect in the focused slot (the push buttons
    // of the slot: the engine loads on the press and wraps around the visible list); the
    // running effect goes off
    function step(control) {
        root.ensureFocus();
        root.allOff();
        control.value = 1;
        control.value = 0;
    }
    // BEAT ◀▶: one step of the beat (a tenth of the depth for an effect without one);
    // the effect keeps playing
    function stepBeat(control) {
        root.ensureFocus();
        control.value = 1;
        control.value = 0;
    }
    // 0.5 -> "1/2", 2 -> "2" (as the BEAT FX screens of rekordbox)
    function beatFraction(beats) {
        const names = {
            "0.125": "1/8",
            "0.25": "1/4",
            "0.5": "1/2",
            "0.75": "3/4"
        };
        const key = String(Math.round(beats * 1000) / 1000);
        if (names[key] !== undefined)
            return names[key];
        if (Math.abs(beats - Math.round(beats)) < 0.001)
            return String(Math.round(beats));
        return beats.toFixed(2);
    }

    Mixxx.ControlProxy {
        id: focusedControl

        group: root.unitGroup
        key: "focused_effect"
    }
    Mixxx.ControlProxy {
        id: beatsControl

        group: root.slotGroup
        key: "beats"
    }
    Mixxx.ControlProxy {
        id: beatsUpControl

        group: root.slotGroup
        key: "beats_up"
    }
    Mixxx.ControlProxy {
        id: beatsDownControl

        group: root.slotGroup
        key: "beats_down"
    }
    Mixxx.ControlProxy {
        id: enabledControl

        group: root.slotGroup
        key: "enabled"
    }
    Mixxx.ControlProxy {
        id: enabled1

        group: "[EffectRack1_EffectUnit1_Effect1]"
        key: "enabled"
    }
    Mixxx.ControlProxy {
        id: enabled2

        group: "[EffectRack1_EffectUnit1_Effect2]"
        key: "enabled"
    }
    Mixxx.ControlProxy {
        id: enabled3

        group: "[EffectRack1_EffectUnit1_Effect3]"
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

        // The three effects of the unit: the name of each, blue while it is on, lighter gray
        // for the one the page works on; a tap works on that one (BEAT ◀▶)
        Item {
            height: root.tabsHeight
            width: parent.width

            Repeater {
                model: 3

                Skin.StageRightButton {
                    id: tab

                    required property int index
                    readonly property int number: tab.index + 1
                    readonly property var tabSlot: Mixxx.EffectsManager.getEffectSlot(1, tab.number)
                    readonly property bool focusedTab: root.effectNumber === tab.number

                    fillColor: tab.focusedTab ? Theme.stageTabOn : Theme.stageTab2
                    height: parent.height
                    highlight: root.enabledSwitches[tab.index].value > 0
                    pixelSize: root.roomy ? 11 : 10
                    text: root.labelOf(tab.tabSlot ? tab.tabSlot.effectId : "").toUpperCase()
                    textColor: tab.focusedTab ? Theme.white : Theme.stageLabel
                    width: Math.round((tab.index + 1) * (parent.width + 2) / 3) - Math.round(tab.index * (parent.width + 2) / 3)
                    x: Math.round(tab.index * (parent.width + 2) / 3) - 1

                    onClicked: root.focusSlot(tab.number)

                    // The one the page works on: a white line at its foot
                    Rectangle {
                        anchors.bottom: parent.bottom
                        anchors.bottomMargin: 1
                        anchors.left: parent.left
                        anchors.leftMargin: 1
                        anchors.right: parent.right
                        anchors.rightMargin: 1
                        color: Theme.white
                        height: 2
                        visible: tab.focusedTab
                    }
                }
            }
        }
        // The focused effect: lit blue while it is on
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

                onClicked: root.toggleFocused()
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
        // The tempo, in a black box; on the right the beat of the effect between two
        // arrows (BEAT ◀▶ as in rekordbox: a tap on the left half steps it down, on the
        // right half up) or, for an effect without one, one beat in milliseconds
        Rectangle {
            color: Theme.stageBlack
            height: root.bpmHeight
            width: parent.width

            Skin.StageRightReadout {
                anchors.left: parent.left
                anchors.leftMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                unit: "BPM"
                value: root.bpm > 0 ? root.bpm.toFixed(1) : "--"
                valueSize: Math.round(root.bpmHeight * 0.94)
            }
            Row {
                id: beatRow

                anchors.right: parent.right
                anchors.rightMargin: 4
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2
                visible: root.effectBeats > 0

                Skin.StageText {
                    anchors.verticalCenter: parent.verticalCenter
                    color: Theme.stageLabel
                    font.pixelSize: Math.round(root.bpmHeight * 0.6)
                    text: "‹"
                }
                Skin.StageRightReadout {
                    anchors.verticalCenter: parent.verticalCenter
                    unit: "BEAT"
                    value: root.effectBeats > 0 ? root.beatFraction(root.effectBeats) : ""
                    valueSize: Math.round(root.bpmHeight * 0.5)
                }
                Skin.StageText {
                    anchors.verticalCenter: parent.verticalCenter
                    color: Theme.stageLabel
                    font.pixelSize: Math.round(root.bpmHeight * 0.6)
                    text: "›"
                }
            }
            // The right part of the box, the same width whatever the beat says ("1/2" or
            // "2"): its left half one step down, its right half one step up (on the
            // emulator a fitted area moved under the finger as the text changed)
            MouseArea {
                anchors.bottom: parent.bottom
                anchors.right: parent.right
                anchors.top: parent.top
                enabled: beatRow.visible
                width: Math.max(beatRow.width + 12, Math.round(parent.width * 0.45))

                onClicked: mouse => root.stepBeat(mouse.x < width / 2 ? beatsDownControl : beatsUpControl)
            }
            Skin.StageRightReadout {
                anchors.right: parent.right
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                unit: "msec"
                value: root.beatMs > 0 ? String(root.beatMs) : "--"
                valueSize: Math.round(root.bpmHeight * 0.5)
                visible: !beatRow.visible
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
                if (root.slot && root.slot.effectId !== effectId) {
                    root.ensureFocus();
                    root.allOff();
                    root.slot.effectId = effectId;
                }
                effectPopup.close();
            }
        }

        onOpened: effectList.showCurrent()
    }
}
