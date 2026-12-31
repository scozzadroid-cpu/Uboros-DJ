import "." as Skin
import QtQuick
import QtQuick.Controls.Basic
import "Theme"

// A short message over the interface: what was just done, or what went wrong. A touch
// closes it; it takes no focus and goes away by itself. ApplicationWindow.window.showNotice()
Popup {
    id: root

    property color accent: Theme.white
    property string message: ""

    function show(text, warning) {
        message = text;
        accent = warning ? "#ff9f43" : Theme.white;
        hideTimer.interval = warning ? 9000 : 3000;
        open();
        hideTimer.restart();
    }

    closePolicy: Popup.CloseOnPressOutside | Popup.CloseOnEscape
    focus: false
    modal: false
    padding: 12
    // No transition: instant, nothing animated while the music plays
    enter: null
    exit: null

    background: Rectangle {
        border.color: root.accent
        border.width: 1
        color: Theme.darkGray3
        radius: Theme.radiusLarge
    }
    contentItem: Text {
        color: Theme.white
        font.family: Theme.fontFamily
        font.pixelSize: 15
        text: root.message
        wrapMode: Text.WordWrap
    }

    Timer {
        id: hideTimer

        onTriggered: root.close()
    }
}
