import "." as Skin
import QtQuick 2.12
import "Theme"

// Interface profile "Stage": the Play page of a stand-alone player screen. A
// column per deck at the left, the two waveforms stacked in the middle and a
// panel for the effects and the key at the right; the deck panels stay at the
// bottom (the DeckRow of main.qml). main.qml loads this while the profile is
// "stage" and the waveform view is on; the Browse page is its library view.
// The arrangement is that of the stand-alone DJ players with a big screen
// (waveforms first); the code and the look are this app's own.
Item {
    id: root

    // main.qml's window, set by its Loader
    property var host: null
    readonly property int deckColumnWidth: 104
    readonly property int rightPanelWidth: Math.max(150, Math.min(210, Math.round(width * 0.23)))
    // The deck panels at the bottom
    readonly property real panelsHeight: Math.max(leftPanel.implicitHeight, rightPanel.implicitHeight)
    readonly property real rowHeight: Math.max(0, Math.floor((height - panelsHeight) / 2))
    // The deck whose track details are open over the waveforms ("" = closed): a tap on the
    // title of a deck panel opens them, a tap on them closes them
    property string infoGroup: ""

    onVisibleChanged: {
        if (!visible)
            infoGroup = "";
    }

    Rectangle {
        anchors.fill: parent
        color: Theme.darkGray
    }
    Repeater {
        model: ["[Channel1]", "[Channel2]"]

        Item {
            id: row

            required property int index
            required property string modelData

            height: root.rowHeight
            width: root.width - root.rightPanelWidth
            y: row.index * root.rowHeight

            Skin.StageDeckColumn {
                group: row.modelData
                height: parent.height
                width: root.deckColumnWidth
            }
            Skin.WaveformDisplay {
                group: row.modelData
                height: parent.height
                width: parent.width - root.deckColumnWidth
                x: root.deckColumnWidth
            }
        }
    }
    Skin.StageInfoPanel {
        group: root.infoGroup !== "" ? root.infoGroup : "[Channel1]"
        height: root.rowHeight * 2
        visible: root.infoGroup !== ""
        width: root.width - root.rightPanelWidth - root.deckColumnWidth
        x: root.deckColumnWidth

        onClosed: root.infoGroup = ""
    }
    Skin.StageRightPanel {
        height: root.rowHeight * 2
        width: root.rightPanelWidth
        x: root.width - width
    }
    Row {
        anchors.bottom: parent.bottom
        height: root.panelsHeight
        width: parent.width

        Skin.StageDeckPanel {
            id: leftPanel

            group: "[Channel1]"
            height: parent.height
            width: Math.floor(parent.width / 2)

            onTitleTapped: root.infoGroup = root.infoGroup === group ? "" : group
        }
        Skin.StageDeckPanel {
            id: rightPanel

            group: "[Channel2]"
            height: parent.height
            width: Math.ceil(parent.width / 2)

            onTitleTapped: root.infoGroup = root.infoGroup === group ? "" : group
        }
    }
}
