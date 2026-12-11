import "." as Skin
import Mixxx 1.0 as Mixxx
import QtQuick 2.12
import "Theme"

// Interface profile "Stage" (StageLayout.qml): the details of the track of a
// deck, over the two waveforms (opened by a tap on the title of a deck panel,
// closed by a tap anywhere on it). Rows of label and value, like the
// information screen of a stand-alone player, and the artwork at the right.
Rectangle {
    id: root

    // The deck whose track is shown
    property string group: "[Channel1]"
    readonly property int deckNumber: parseInt(group.replace(/\D/g, ""))
    property var deckPlayer: Mixxx.PlayerManager.getPlayer(group)
    property var track: deckPlayer ? deckPlayer.currentTrack : null
    readonly property real fileBpm: fileBpmControl.value
    // Label and text of each row; empty values show "--"
    readonly property var rows: [
        {
            "label": "TITLE",
            "text": track ? track.title : ""
        },
        {
            "label": "ARTIST",
            "text": track ? track.artist : ""
        },
        {
            "label": "ALBUM",
            "text": track ? track.album : ""
        },
        {
            "label": "TIME",
            "text": track && track.duration > 0 ? clock(track.duration) : ""
        },
        {
            "label": "BPM",
            "text": fileBpm > 0 ? fileBpm.toFixed(1) + " bpm" : ""
        },
        {
            "label": "KEY",
            "text": track ? track.keyText : ""
        },
        {
            "label": "GENRE",
            "text": track ? track.genre : ""
        },
        {
            "label": "YEAR",
            // "0" is the year of a track without one
            "text": track && track.year !== "0" ? track.year : ""
        }
    ]

    signal closed

    function clock(seconds) {
        const total = Math.round(seconds);
        const rest = total % 60;
        return Math.floor(total / 60) + ":" + (rest < 10 ? "0" : "") + rest;
    }

    color: Theme.stageBlack

    Mixxx.ControlProxy {
        id: fileBpmControl

        group: root.group
        key: "file_bpm"
    }
    // The rows at the left, a 2 px black gap between them
    Column {
        id: list

        anchors.bottom: parent.bottom
        anchors.bottomMargin: 4
        anchors.left: parent.left
        anchors.leftMargin: 4
        anchors.right: art.left
        anchors.rightMargin: 8
        anchors.top: parent.top
        anchors.topMargin: 4
        spacing: 2

        Repeater {
            model: root.rows

            Rectangle {
                id: row

                required property int index
                required property var modelData
                readonly property bool first: index === 0

                color: first ? Theme.stageTab : Theme.stageBar
                height: Math.floor((list.height - (root.rows.length + 1) * list.spacing) / (root.rows.length + 1))
                width: list.width

                Skin.StageText {
                    anchors.left: parent.left
                    anchors.leftMargin: 8
                    anchors.verticalCenter: parent.verticalCenter
                    color: Theme.stageLabel
                    font.pixelSize: 10
                    font.weight: Theme.weightLabel
                    text: row.modelData.label
                    width: 46
                }
                Skin.StageText {
                    anchors.left: parent.left
                    anchors.leftMargin: 58
                    anchors.right: parent.right
                    anchors.rightMargin: 8
                    anchors.verticalCenter: parent.verticalCenter
                    color: Theme.white
                    elide: Text.ElideRight
                    font.pixelSize: row.first ? 20 : 18
                    text: row.modelData.text ? row.modelData.text : "--"
                }
            }
        }
        // The marks of the library: the star (favourite) and the skull (dangerous to play)
        Rectangle {
            color: Theme.stageBar
            height: Math.floor((list.height - (root.rows.length + 1) * list.spacing) / (root.rows.length + 1))
            width: list.width

            Skin.StageText {
                anchors.left: parent.left
                anchors.leftMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                color: Theme.stageLabel
                font.pixelSize: 10
                font.weight: Theme.weightLabel
                text: "MARKS"
                width: 46
            }
            Row {
                anchors.left: parent.left
                anchors.leftMargin: 58
                anchors.verticalCenter: parent.verticalCenter
                spacing: 8

                Skin.StageText {
                    color: favouriteControl.value > 0 ? Theme.favouriteColor : Theme.stageDim
                    font.pixelSize: 18
                    text: "\u2605"
                }
                Skin.StageText {
                    color: skullControl.value > 0 ? Theme.skullColor : Theme.stageDim
                    font.pixelSize: 18
                    text: "\u2620"
                }
            }
            Mixxx.ControlProxy {
                id: favouriteControl

                group: root.group
                key: "favorite"
            }
            Mixxx.ControlProxy {
                id: skullControl

                group: root.group
                key: "skull"
            }
        }
    }
    // The artwork (a gray square with a note when the track has none) and the deck
    Item {
        id: art

        anchors.bottom: parent.bottom
        anchors.bottomMargin: 4
        anchors.right: parent.right
        anchors.rightMargin: 8
        anchors.top: parent.top
        anchors.topMargin: 4
        width: Math.max(96, Math.min(parent.width * 0.34, parent.height - 40))

        Skin.StageText {
            anchors.right: parent.right
            anchors.top: parent.top
            color: Theme.stageLabel
            font.pixelSize: 14
            font.weight: Theme.weightLabel
            text: "DECK " + root.deckNumber
        }
        Rectangle {
            id: cover

            anchors.bottom: parent.bottom
            anchors.horizontalCenter: parent.horizontalCenter
            color: Theme.stageBar
            height: width
            width: Math.min(parent.width, parent.height - 22)

            Skin.StageText {
                anchors.centerIn: parent
                color: Theme.stageDim
                font.pixelSize: Math.max(8, cover.width * 0.4)
                text: "♪"
                visible: coverImage.status !== Image.Ready
            }
            Image {
                id: coverImage

                anchors.fill: parent
                asynchronous: true
                fillMode: Image.PreserveAspectCrop
                source: root.track && root.track.coverArtUrl ? root.track.coverArtUrl : ""
            }
        }
    }
    MouseArea {
        anchors.fill: parent

        onClicked: root.closed()
    }
}
