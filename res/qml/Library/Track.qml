import QtQuick

MouseArea {
    id: dragArea

    required property var capabilities

    // On touch screens dragging must scroll the list, not move the cell
    drag.target: Qt.platform.os === "android" ? null : value
    acceptedButtons: Qt.LeftButton | Qt.RightButton
    onClicked: (mouse) => {
        if (mouse.button === Qt.RightButton)
            openContextMenu(mouse)
    }
    onPressAndHold: (mouse) => {
        // Long press opens the menu on touch screens too ("Load to" deck)
        if (mouse.source === Qt.MouseEventNotSynthesized || Qt.platform.os === "android")
            openContextMenu(mouse)
    }

    // The menu belongs to the list (TrackMenu.qml): this cell may go away while it is open
    function openContextMenu(mouse) {
        tableView.openTrackMenu(row, cellData.track, capabilities, dragArea.mapToItem(null, mouse.x, mouse.y));
    }
}
