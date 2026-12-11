import "." as Skin
import Mixxx 1.0 as Mixxx
import QtQuick 2.12
import "Theme"

// Interface profile "Stage", grid page of the right panel: for each deck the
// BPM of the beat grid of its track and the buttons that edit that grid. Each
// button is one push-button control of the engine, pressed (1) and released (0)
// like Skin.ControlButton does; the engine acts on the press. A change is saved
// with the track in the library, and UNDO takes the last ones back for as long
// as the track stays loaded. The engine ignores the buttons without a track,
// without a grid and, for every edit, with a locked grid: they are dimmed.
Item {
    id: root

    // Six equal columns; the readout of the BPM takes two of them
    readonly property int columns: 6
    // Space above and below the two decks, and between them
    readonly property int edge: 3
    readonly property int gap: 4
    // First row of a deck: the readout and the buttons that move the grid.
    // size: pixels of the label; repeat: held down, the button repeats
    readonly property var moveButtons: [
        {
            "text": "‹",
            "key": "beats_translate_earlier",
            "gate": "edit",
            "size": 24,
            "repeat": true
        },
        {
            "text": "›",
            "key": "beats_translate_later",
            "gate": "edit",
            "size": 24,
            "repeat": true
        },
        {
            "text": "SET",
            "key": "beats_translate_curpos",
            "gate": "edit",
            "size": 9
        },
        {
            "text": "",
            "key": "bpmlock",
            "gate": "lock",
            "toggle": true
        }
    ]
    // Second row: the tempo of the grid and the way back
    readonly property var tempoButtons: [
        {
            "text": "−",
            "key": "beats_adjust_slower",
            "gate": "tempo",
            "size": 20,
            "repeat": true
        },
        {
            "text": "+",
            "key": "beats_adjust_faster",
            "gate": "tempo",
            "size": 20,
            "repeat": true
        },
        {
            "text": "½",
            "key": "beats_set_halve",
            "gate": "tempo",
            "size": 15
        },
        {
            "text": "×2",
            "key": "beats_set_double",
            "gate": "tempo",
            "size": 14
        },
        {
            "text": "TAP",
            "key": "bpm_tap",
            "gate": "tempo",
            "size": 9
        },
        {
            "text": "UNDO",
            "key": "beats_undo_adjustment",
            "gate": "undo",
            "size": 9
        }
    ]

    Rectangle {
        anchors.fill: parent
        color: Theme.stageRow
    }
    Column {
        anchors.bottomMargin: root.edge
        anchors.fill: parent
        anchors.leftMargin: 4
        anchors.rightMargin: 4
        anchors.topMargin: root.edge
        spacing: root.gap

        Repeater {
            model: ["[Channel1]", "[Channel2]"]

            Item {
                id: block

                required property string modelData
                readonly property color deckColor: Theme.deckColor(block.modelData)
                readonly property int deckNumber: parseInt(block.modelData.replace(/\D/g, ""))
                readonly property int cell: Math.floor(block.width / root.columns)
                readonly property int rowHeight: Math.min(46, Math.floor(block.height / 2))
                readonly property bool loaded: loadedControl.value > 0
                // Without a grid the BPM is 0; none of these buttons makes one
                readonly property bool hasGrid: block.loaded && fileBpmControl.value > 0
                // The lock control keeps its value after an eject
                readonly property bool locked: block.loaded && lockControl.value > 0
                readonly property bool synced: syncControl.value > 0
                // Which buttons may work now. Editing the BPM of a deck in sync
                // is off: the sync would follow the new BPM and change the
                // speed of the deck, or of the decks that follow it. UNDO is
                // off with a locked grid: the engine would drop a step of its
                // stack and refuse to apply it
                readonly property var gates: ({
                        "edit": block.hasGrid && !block.locked,
                        "tempo": block.hasGrid && !block.locked && !block.synced,
                        "undo": block.loaded && !block.locked && undoControl.value > 0,
                        "lock": block.loaded
                    })
                // The line above the BPM tells why the buttons are dimmed
                readonly property bool alert: block.loaded && !block.gates.tempo
                readonly property string note: {
                    if (!block.loaded)
                        return "NO TRACK";
                    if (!block.hasGrid)
                        return "NO GRID";
                    if (block.locked)
                        return "LOCKED";
                    if (block.synced)
                        return "SYNC ON";
                    return "DECK " + block.deckNumber;
                }

                height: Math.floor((root.height - 2 * root.edge - root.gap) / 2)
                width: parent.width

                Mixxx.ControlProxy {
                    id: loadedControl

                    group: block.modelData
                    key: "track_loaded"
                }
                // The BPM of the grid (what the buttons change), not the one
                // of the tempo fader
                Mixxx.ControlProxy {
                    id: fileBpmControl

                    group: block.modelData
                    key: "file_bpm"
                }
                Mixxx.ControlProxy {
                    id: lockControl

                    group: block.modelData
                    key: "bpmlock"
                }
                Mixxx.ControlProxy {
                    id: undoControl

                    group: block.modelData
                    key: "beats_undo_possible"
                }
                Mixxx.ControlProxy {
                    id: syncControl

                    group: block.modelData
                    key: "sync_enabled"
                }
                Component {
                    id: buttonDelegate

                    Skin.StageRightButton {
                        id: btn

                        required property var modelData
                        // 1 was written and the 0 is still to come
                        property bool sent: false

                        // Let go, cancelled, disabled or destroyed in the
                        // middle of a press: the control must not stay at 1
                        function letGo() {
                            if (btn.sent) {
                                btn.sent = false;
                                control.value = 0;
                            }
                        }

                        // Held down, Qt repeats pressed() and released(): one
                        // more step of the grid each time
                        autoRepeat: btn.modelData.repeat === true
                        autoRepeatDelay: 450
                        autoRepeatInterval: 110
                        enabled: block.gates[btn.modelData.gate]
                        height: block.rowHeight
                        highlight: btn.modelData.toggle === true && block.locked
                        litTextColor: Theme.white
                        textColor: Theme.white
                        width: block.cell

                        Component.onDestruction: btn.letGo()
                        onCanceled: btn.letGo()
                        onEnabledChanged: {
                            if (!btn.enabled)
                                btn.letGo();
                        }
                        onPressed: {
                            if (btn.modelData.toggle) {
                                // The engine flips the lock at any request,
                                // whatever the value is
                                control.value = control.value > 0 ? 0 : 1;
                                return;
                            }
                            btn.sent = true;
                            control.value = 1;
                        }
                        onReleased: btn.letGo()

                        contentItem: Item {
                            Skin.StageText {
                                anchors.centerIn: parent
                                color: btn.foregroundColor
                                font.pixelSize: btn.modelData.size || 10
                                font.weight: btn.modelData.size > 12 ? Font.Normal : Theme.weightLabel
                                fontSizeMode: Text.HorizontalFit
                                horizontalAlignment: Text.AlignHCenter
                                minimumPixelSize: 6
                                text: btn.modelData.text
                                verticalAlignment: Text.AlignVCenter
                                visible: btn.modelData.toggle !== true
                                width: btn.width - 6
                            }
                            // The padlock: closed while the grid is locked,
                            // the shackle swung open if not
                            Item {
                                anchors.centerIn: parent
                                height: 16
                                visible: btn.modelData.toggle === true
                                width: 14

                                Rectangle {
                                    border.color: btn.foregroundColor
                                    border.width: 2
                                    color: "transparent"
                                    height: 11
                                    radius: 4
                                    rotation: block.locked ? 0 : 30
                                    transformOrigin: Item.BottomRight
                                    width: 9
                                    x: 2.5
                                    y: block.locked ? 0 : -1
                                }
                                Rectangle {
                                    color: btn.foregroundColor
                                    height: 9
                                    width: 14
                                    y: 7

                                    Rectangle {
                                        anchors.centerIn: parent
                                        color: btn.lit ? Theme.stageBlue : Theme.stageTab2
                                        height: 3
                                        width: 3
                                    }
                                }
                            }
                        }

                        Mixxx.ControlProxy {
                            id: control

                            group: block.modelData
                            key: btn.modelData.key
                        }
                    }
                }
                Column {
                    // The six columns are centered
                    x: Math.floor((block.width - root.columns * block.cell) / 2)

                    Row {
                        // The readout of the BPM: a black box, the color of the
                        // deck in a thin line over it
                        Item {
                            height: block.rowHeight
                            width: 2 * block.cell

                            Rectangle {
                                anchors.fill: parent
                                anchors.margins: 1
                                color: Theme.stageBlack

                                Rectangle {
                                    color: block.deckColor
                                    height: 2
                                    width: parent.width
                                }
                                Column {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    anchors.verticalCenter: parent.verticalCenter
                                    anchors.verticalCenterOffset: 2
                                    width: parent.width - 6

                                    Skin.StageText {
                                        color: block.alert ? Theme.stageOrange : Theme.stageLabel
                                        font.letterSpacing: 0.4
                                        font.pixelSize: 9
                                        font.weight: Theme.weightLabel
                                        fontSizeMode: Text.HorizontalFit
                                        horizontalAlignment: Text.AlignHCenter
                                        lineHeight: 10
                                        lineHeightMode: Text.FixedHeight
                                        minimumPixelSize: 6
                                        text: block.note
                                        width: parent.width
                                    }
                                    Skin.StageText {
                                        color: Theme.white
                                        font.features: Theme.numericFeatures
                                        font.pixelSize: 19
                                        font.weight: Font.Light
                                        fontSizeMode: Text.HorizontalFit
                                        horizontalAlignment: Text.AlignHCenter
                                        lineHeight: 20
                                        lineHeightMode: Text.FixedHeight
                                        minimumPixelSize: 9
                                        text: block.hasGrid ? fileBpmControl.value.toFixed(2) : "--"
                                        width: parent.width
                                    }
                                }
                            }
                        }
                        Repeater {
                            delegate: buttonDelegate
                            model: root.moveButtons
                        }
                    }
                    Row {
                        Repeater {
                            delegate: buttonDelegate
                            model: root.tempoButtons
                        }
                    }
                }
            }
        }
    }
}
