import QtQuick
import "Theme"

// A row of the Auto Mix playlist choice: a tick box, the name, how many tracks.
Rectangle {
    id: root

    // Colour of the tick and the frame when checked
    property color accent: "#4ee04e"
    property bool checked: false
    // Number of tracks (or empty)
    property var detail: ""
    property string name: ""

    signal toggled

    border.color: root.checked ? root.accent : Theme.deckLineColor
    border.width: 1
    color: root.checked ? Qt.darker(root.accent, 4) : "transparent"
    implicitHeight: 40
    radius: Theme.radiusMedium

    Rectangle {
        id: box

        anchors.left: parent.left
        anchors.leftMargin: 10
        anchors.verticalCenter: parent.verticalCenter
        border.color: root.checked ? root.accent : Theme.textMutedColor
        border.width: 1
        color: root.checked ? root.accent : "transparent"
        height: 18
        radius: 4
        width: 18

        Text {
            anchors.centerIn: parent
            color: "#000000"
            font.pixelSize: 13
            font.weight: Font.Bold
            text: "✓"
            visible: root.checked
        }
    }
    Text {
        anchors.left: box.right
        anchors.leftMargin: 10
        anchors.right: count.left
        anchors.rightMargin: 8
        anchors.verticalCenter: parent.verticalCenter
        color: Theme.white
        elide: Text.ElideRight
        font.family: Theme.fontFamily
        font.pixelSize: 15
        text: root.name
    }
    Text {
        id: count

        anchors.right: parent.right
        anchors.rightMargin: 10
        anchors.verticalCenter: parent.verticalCenter
        color: Theme.textMutedColor
        font.family: Theme.fontFamily
        font.pixelSize: 13
        text: root.detail
    }
    MouseArea {
        anchors.fill: parent

        onClicked: root.toggled()
    }
}
