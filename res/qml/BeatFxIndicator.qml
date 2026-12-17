import Mixxx 1.0 as Mixxx
import QtQuick 2.12
import "Theme"

// BEAT FX of the DDJ-FLX4 (effect unit 1) in the toolbar: the effect armed
// by BEAT FX SELECT, its beat (BEAT ◀▶, as in rekordbox), whether it is on,
// the channels of the CH SELECT switch and the LEVEL/DEPTH. A tap switches
// the effect on/off like the BEAT FX ON/OFF button.
Rectangle {
    id: root

    readonly property string unitGroup: "[EffectRack1_EffectUnit1]"
    readonly property int focused: Math.max(1, focusedControl.value)
    readonly property string slotGroup: "[EffectRack1_EffectUnit1_Effect" + focused + "]"
    readonly property var effectSlot: Mixxx.EffectsManager.getEffectSlot(1, focused)
    readonly property bool on: enabledControl.value > 0
    readonly property string effectName: {
        const id = effectSlot ? effectSlot.effectId : "";
        if (!id)
            return qsTr("no effect");
        const model = Mixxx.EffectsManager.visibleEffectsModel;
        for (let i = 0; model && i < model.rowCount(); i++) {
            const entry = model.get(i);
            if (entry && entry.effectId === id)
                return entry.display;
        }
        const last = id.split(/[.#\/]/).pop();
        return last.charAt(0).toUpperCase() + last.slice(1);
    }
    // BEAT ◀▶ (as in rekordbox): the beat fraction of the effect, "" for an effect
    // without a time in beats (Reverb, Bitcrusher: there BEAT ◀▶ move its depth)
    readonly property string beatsLabel: effectSlot && effectSlot.effectId && beatsControl.value > 0
            ? root.beatFraction(beatsControl.value) : ""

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

    readonly property string channels: {
        const ch1 = ch1Control.value > 0;
        const ch2 = ch2Control.value > 0;
        if (ch1 && ch2)
            return "1&2";
        if (ch1)
            return "CH1";
        if (ch2)
            return "CH2";
        return "—";
    }

    // Natural width (all the parts); the toolbar may give less: then the label
    // "BEAT FX" is dropped and the effect name is shortened (nothing here depends
    // on root.width, so no binding loop)
    // ("ON" only shows while the effect is on: off is the grey frame, no word needed)
    // Rounded up with 2 px to spare: an int that drops a fraction of a pixel
    // made the name a hair too narrow and "Echo" became "Ec…"
    readonly property int fullWidth: Math.ceil(labelText.implicitWidth + Math.ceil(nameMetrics.advanceWidth)
            + (beatsText.visible ? beatsText.implicitWidth + row.spacing : 0)
            + (on ? stateText.implicitWidth + row.spacing : 0) + channelsText.implicitWidth + 2 * row.spacing + 20) + 2

    // Stage: a flat band like the BEAT FX of a stand-alone player's screen: gray while the
    // effect is off, the blue of what is selected while it is on, white name, square corners
    readonly property color stageDim: on ? Qt.rgba(1, 1, 1, 0.78) : Theme.stageLabel

    implicitWidth: fullWidth
    implicitHeight: 30
    radius: Theme.isStage ? 0 : 6
    color: Theme.isStage ? (on ? Theme.stageBlue : Theme.stageTab) : (on ? "#2f6b1f" : Theme.darkGray2)
    border.width: 1
    border.color: Theme.isStage ? (on ? Theme.stageBlue : Theme.stageTab) : (on ? "#4ee04e" : "#6b6b6b")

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
        id: beatsControl

        group: root.slotGroup
        key: "beats"
    }

    Mixxx.ControlProxy {
        id: ch1Control

        group: root.unitGroup
        key: "group_[Channel1]_enable"
    }

    Mixxx.ControlProxy {
        id: ch2Control

        group: root.unitGroup
        key: "group_[Channel2]_enable"
    }

    Mixxx.ControlProxy {
        id: mixControl

        group: root.unitGroup
        key: "mix"
    }

    Mixxx.ControlProxy {
        id: slot1Enabled

        group: "[EffectRack1_EffectUnit1_Effect1]"
        key: "enabled"
    }

    Mixxx.ControlProxy {
        id: slot2Enabled

        group: "[EffectRack1_EffectUnit1_Effect2]"
        key: "enabled"
    }

    Mixxx.ControlProxy {
        id: slot3Enabled

        group: "[EffectRack1_EffectUnit1_Effect3]"
        key: "enabled"
    }

    // Natural width of the effect name, measured apart: the Text below has an
    // explicit width and elides, so its implicitWidth can follow the shortened text
    TextMetrics {
        id: nameMetrics

        font: nameText.font
        text: root.effectName
    }

    Row {
        id: row

        anchors.centerIn: parent
        spacing: 8

        Text {
            id: labelText

            visible: root.width >= root.fullWidth
            text: "BEAT FX"
            color: Theme.isStage ? root.stageDim : Theme.textMutedColor
            font.family: Theme.fontFamily
            font.pixelSize: Theme.isStage ? 12 : Theme.textFontPixelSize - 3
            font.letterSpacing: Theme.capsLetterSpacing
            font.weight: Theme.weightLabel
            anchors.verticalCenter: parent.verticalCenter
        }
        Text {
            id: nameText

            // Shortened (with ...) only when the toolbar is too narrow
            width: Math.max(24, Math.min(Math.ceil(nameMetrics.advanceWidth), root.width - 20
                    - (labelText.visible ? labelText.implicitWidth + row.spacing : 0)
                    - (beatsText.visible ? beatsText.implicitWidth + row.spacing : 0)
                    - (root.on ? stateText.implicitWidth + row.spacing : 0)
                    - channelsText.implicitWidth - row.spacing))
            elide: Text.ElideRight
            text: root.effectName
            color: Theme.isStage ? Theme.white : (root.on ? "#b9ff9e" : Theme.white)
            font.family: Theme.fontFamily
            font.pixelSize: Theme.isStage ? 16 : Theme.textFontPixelSize
            font.weight: Theme.isStage ? Font.Normal : Font.Bold
            anchors.verticalCenter: parent.verticalCenter
        }
        // The beat of BEAT ◀▶ (1/2, 3/4, 2...)
        Text {
            id: beatsText

            visible: root.beatsLabel !== ""
            text: root.beatsLabel
            color: Theme.isStage ? Theme.white : (root.on ? "#b9ff9e" : Theme.white)
            font.family: Theme.fontFamily
            font.pixelSize: Theme.isStage ? 14 : Theme.textFontPixelSize - 1
            font.weight: Theme.weightLabel
            anchors.verticalCenter: parent.verticalCenter
        }
        Text {
            id: stateText

            visible: root.on
            text: "ON"
            color: Theme.isStage ? Theme.white : "#4ee04e"
            font.family: Theme.fontFamily
            font.pixelSize: Theme.isStage ? 12 : Theme.textFontPixelSize - 2
            font.weight: Theme.weightLabel
            anchors.verticalCenter: parent.verticalCenter
        }
        Text {
            id: channelsText

            text: root.channels + "  " + Math.round(mixControl.value * 100) + "%"
            color: Theme.isStage ? root.stageDim : Theme.textMutedColor
            font.family: Theme.fontFamily
            font.pixelSize: Theme.isStage ? 13 : Theme.textFontPixelSize - 2
            anchors.verticalCenter: parent.verticalCenter
        }
    }

    MouseArea {
        anchors.fill: parent
        // One BEAT FX at a time (as on the FLX4)
        onClicked: {
            const turnOn = !root.on;
            if (turnOn) {
                slot1Enabled.value = 0;
                slot2Enabled.value = 0;
                slot3Enabled.value = 0;
            }
            enabledControl.value = turnOn ? 1 : 0;
        }
    }
}
