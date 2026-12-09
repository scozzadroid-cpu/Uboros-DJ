import "." as Skin
import Mixxx 1.0 as Mixxx
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "Theme"

// Where Auto Mix may pick from: opened by a long press on the AUTO MIX button.
// For now Auto Mix picks from the tracks of USB drives only (they are analysed and better
// kept than the phone's). Nothing ticked = all the tracks of the drives; or any mix of, for
// each drive that is connected, the whole drive or its playlists. The sources are in groups
// (one per drive) that open and close with a tap on the title; the box of a title ticks or
// clears the whole group. All the ticked sources are one pool, Auto Mix does not have to
// finish one before the next. When the pool is used up it goes back to all the tracks of
// the drives by itself (AutoMixNotice warns first).
// The choice lives while the app runs.
Popup {
    id: root

    // Rows {kind: "item"|"header", key, name, tracks, group}, read when the popup opens
    property var rows: []
    // The groups that are open: {group: true}
    property var openGroups: ({})
    // Keys ticked now (from the AutoMix singleton)
    readonly property var chosen: Mixxx.AutoMix.playlists
    // What the list shows: the items of a closed group are left out
    readonly property var shown: root.rows.filter(function (row) {
        return row.kind === "header" || row.group === "" || root.openGroups[row.group] === true;
    })

    function isChosen(key) {
        return root.chosen.indexOf(key) >= 0;
    }
    function groupKeys(group) {
        return root.rows.filter(function (row) {
            return row.kind === "item" && row.group === group;
        }).map(function (row) {
            return row.key;
        });
    }
    // How many of the group are ticked
    function chosenIn(group) {
        return root.groupKeys(group).filter(function (key) {
            return root.chosen.indexOf(key) >= 0;
        }).length;
    }
    function toggleOpen(group) {
        const next = Object.assign({}, root.openGroups);
        next[group] = !next[group];
        root.openGroups = next;
    }
    // A group with nothing ticked is all ticked, one with all ticked is cleared
    function toggleGroup(group) {
        const keys = root.groupKeys(group);
        Mixxx.AutoMix.setKeysSelected(keys, root.chosenIn(group) < keys.length);
    }

    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    modal: false
    padding: 12
    // No transition: instant, nothing animated while the music plays
    enter: null
    exit: null

    onAboutToShow: {
        root.rows = Mixxx.AutoMix.availableSources();
        // The groups with something ticked are open, the others closed
        const next = {};
        for (const row of root.rows) {
            if (row.kind === "item" && row.group !== "" && root.isChosen(row.key))
                next[row.group] = true;
        }
        root.openGroups = next;
    }

    background: Rectangle {
        border.color: Theme.deckLineColor
        border.width: 1
        color: Theme.darkGray3
        radius: Theme.radiusLarge
    }
    contentItem: ColumnLayout {
        spacing: 8

        // Title and Done in one line: the list needs the room
        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Text {
                Layout.fillWidth: true
                color: "#4ee04e"
                elide: Text.ElideRight
                font.capitalization: Font.AllUppercase
                font.family: Theme.fontFamily
                font.letterSpacing: 1.2
                font.pixelSize: 12
                font.weight: Theme.weightLabel
                text: qsTr("Auto Mix picks from")
            }
            Skin.Button {
                activeColor: Theme.white
                implicitWidth: 80
                text: qsTr("Done")

                onClicked: root.close()
            }
        }
        // All the tracks of the drives = nothing ticked
        Skin.AutoMixPlaylistRow {
            Layout.fillWidth: true
            checked: root.chosen.length === 0
            name: qsTr("All USB tracks")
            detail: ""

            onToggled: Mixxx.AutoMix.clearPlaylists()
        }
        // No drive: nothing to pick from
        Text {
            Layout.fillWidth: true
            color: Theme.textMutedColor
            font.family: Theme.fontFamily
            font.pixelSize: 12
            text: qsTr("Plug in a USB drive: Auto Mix picks from its tracks only.")
            visible: root.rows.length === 0
            wrapMode: Text.WordWrap
        }
        ListView {
            id: list

            Layout.fillHeight: true
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(contentHeight, 260)
            boundsBehavior: Flickable.StopAtBounds
            clip: true
            model: root.shown
            spacing: 2

            delegate: Item {
                id: entry

                readonly property bool isHeader: modelData.kind === "header"
                // A row of a source: ticked or not
                readonly property bool checked: !isHeader && root.isChosen(modelData.key)
                readonly property bool open: root.openGroups[modelData.group] === true
                // Items of a group are a little to the right of its title
                readonly property int indent: !isHeader && modelData.group !== "" ? 14 : 0
                required property var modelData
                // Ticked in a group: how many, and of how many
                readonly property int groupTotal: isHeader ? root.groupKeys(modelData.group).length : 0
                readonly property int groupChosen: isHeader ? root.chosenIn(modelData.group) : 0

                height: isHeader ? 34 : 40
                width: list.width

                // Title of a group: a tap opens/closes it, the box ticks all of it
                Rectangle {
                    anchors.fill: parent
                    border.color: Theme.deckLineColor
                    border.width: 1
                    color: "transparent"
                    radius: Theme.radiusMedium
                    visible: entry.isHeader

                    Text {
                        id: chevron

                        anchors.left: parent.left
                        anchors.leftMargin: 12
                        anchors.verticalCenter: parent.verticalCenter
                        color: Theme.textMutedColor
                        font.pixelSize: 18
                        rotation: entry.open ? 90 : 0
                        text: "\u203a"
                    }
                    Text {
                        anchors.left: chevron.right
                        anchors.leftMargin: 10
                        anchors.right: groupCount.left
                        anchors.rightMargin: 8
                        anchors.verticalCenter: parent.verticalCenter
                        color: Theme.white
                        elide: Text.ElideRight
                        font.family: Theme.fontFamily
                        font.pixelSize: 14
                        font.weight: Theme.weightLabel
                        text: modelData.name
                    }
                    Text {
                        id: groupCount

                        anchors.right: groupBox.left
                        anchors.rightMargin: 10
                        anchors.verticalCenter: parent.verticalCenter
                        color: entry.groupChosen > 0 ? "#4ee04e" : Theme.textMutedColor
                        font.family: Theme.fontFamily
                        font.pixelSize: 13
                        text: entry.groupChosen + "/" + entry.groupTotal
                    }
                    MouseArea {
                        anchors.fill: parent

                        onClicked: root.toggleOpen(modelData.group)
                    }
                    // All of the group: ticked, partly (a dash) or none
                    Rectangle {
                        id: groupBox

                        anchors.right: parent.right
                        anchors.rightMargin: 10
                        anchors.verticalCenter: parent.verticalCenter
                        border.color: entry.groupChosen > 0 ? "#4ee04e" : Theme.textMutedColor
                        border.width: 1
                        color: entry.groupChosen > 0 && entry.groupChosen === entry.groupTotal ? "#4ee04e" : "transparent"
                        height: 18
                        radius: 4
                        width: 18

                        Text {
                            anchors.centerIn: parent
                            color: entry.groupChosen === entry.groupTotal ? "#000000" : "#4ee04e"
                            font.pixelSize: 13
                            font.weight: Font.Bold
                            text: entry.groupChosen === entry.groupTotal ? "\u2713" : "\u2013"
                            visible: entry.groupChosen > 0
                        }
                        MouseArea {
                            // The finger is bigger than the box
                            anchors.fill: parent
                            anchors.margins: -10

                            onClicked: root.toggleGroup(modelData.group)
                        }
                    }
                }
                Skin.AutoMixPlaylistRow {
                    checked: entry.checked
                    detail: modelData.tracks === undefined ? "" : modelData.tracks
                    name: modelData.name
                    visible: !entry.isHeader
                    width: parent.width - entry.indent
                    x: entry.indent

                    onToggled: Mixxx.AutoMix.setPlaylistSelected(modelData.key, !checked)
                }
            }

            ScrollBar.vertical: ScrollBar {
            }
        }
        Text {
            Layout.fillWidth: true
            color: Theme.textMutedColor
            font.family: Theme.fontFamily
            font.pixelSize: 11
            text: qsTr("Any track of what is ticked, in any order. When they run out: all the tracks of the drive again, with a notice.")
            visible: root.chosen.length > 0
            wrapMode: Text.WordWrap
        }
        // Mix points from the song structure (phrases, drop, outro) when the
        // detector is sure; off = the old points (cues / 32 beats before the end)
        Skin.AutoMixPlaylistRow {
            // Another colour than the playlists: it is a setting, not a choice of tracks
            Layout.fillWidth: true
            accent: "#4dabf7"
            checked: Mixxx.AutoMix.structureMix
            detail: ""
            name: qsTr("Mix points from the song structure")

            onToggled: Mixxx.AutoMix.structureMix = !Mixxx.AutoMix.structureMix
        }
    }
}
