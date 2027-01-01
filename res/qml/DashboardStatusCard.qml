import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "Theme"

// Controller status of the Android hub (PortraitDashboard.qml): connected or not, and the devices
Rectangle {
    id: card

    property int deviceCount: 0
    property bool openedByUser: false
    property var knownDevices: []
    property var unknownDevices: []

    Layout.fillWidth: true
    border.color: card.deviceCount > 0 ? Qt.alpha(Theme.green, 0.6) : Theme.deckLineColor
    border.width: 1
    color: Theme.darkGray2
    implicitHeight: statusColumn.implicitHeight + 28
    radius: 14

    Rectangle {
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 14
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.topMargin: 14
        color: card.deviceCount > 0 ? Theme.green : Theme.red
        radius: 2
        width: 4
    }

    ColumnLayout {
        id: statusColumn

        anchors.left: parent.left
        anchors.leftMargin: 20
        anchors.right: parent.right
        anchors.rightMargin: 14
        anchors.verticalCenter: parent.verticalCenter
        spacing: 8

        RowLayout {
            spacing: 10

            Rectangle {
                color: card.deviceCount > 0 ? Theme.green : Theme.red
                implicitHeight: 12
                implicitWidth: 12
                radius: 6
            }
            Text {
                Layout.fillWidth: true
                color: Theme.white
                font.bold: true
                font.pixelSize: 18
                text: card.deviceCount > 0 ? qsTr("Controller connected") : qsTr("No controller connected")
                wrapMode: Text.WordWrap
            }
        }
        Text {
            Layout.fillWidth: true
            color: Theme.midGray
            font.pixelSize: 14
            text: card.deviceCount > 0 ? (card.openedByUser ? qsTr("Ready.") : qsTr("Switching to the DJ view…")) : qsTr("Connect a DJ controller over USB (OTG adapter or a hub with power delivery). The DJ view opens automatically. Over Bluetooth: Controllers, then Search.")
            wrapMode: Text.WordWrap
        }
        Repeater {
            model: card.knownDevices

            delegate: Text {
                required property var modelData

                Layout.fillWidth: true
                color: Theme.lightGray2
                elide: Text.ElideRight
                font.pixelSize: 14
                text: "• " + modelData.name + (modelData.activeMappingName ? "  (" + modelData.activeMappingName + ")" : "")
            }
        }
        Repeater {
            model: card.unknownDevices

            delegate: Text {
                required property var modelData

                Layout.fillWidth: true
                color: Theme.lightGray2
                elide: Text.ElideRight
                font.pixelSize: 14
                // On Android a MIDI device has no USB product info, so a
                // device with a working mapping is listed here too
                text: "• " + modelData.name + "  " + (modelData.activeMappingName ? "(" + modelData.activeMappingName + ")" : qsTr("(no mapping)"))
            }
        }
        // What cannot be done from the controller
        Repeater {
            model: card.knownDevices.concat(card.unknownDevices)

            delegate: Text {
                required property var modelData

                Layout.fillWidth: true
                color: Theme.midGray
                font.pixelSize: 13
                text: modelData.activeMappingName ? controllerFunctions.notice(modelData) : ""
                visible: text !== ""
                wrapMode: Text.WordWrap
            }
        }
        // The button that switches the EQ knobs between EQ and stems
        Repeater {
            model: card.knownDevices.concat(card.unknownDevices)

            delegate: ColumnLayout {
                id: stemEqRow

                required property var modelData

                Layout.fillWidth: true
                spacing: 8
                visible: stemEqLabel.text !== ""

                Text {
                    id: stemEqLabel

                    Layout.fillWidth: true
                    color: Theme.midGray
                    font.pixelSize: 13
                    text: stemEqRow.modelData.activeMappingName ? controllerFunctions.stemEqText(stemEqRow.modelData) : ""
                    wrapMode: Text.WordWrap
                }
                RowLayout {
                    spacing: 8
                    visible: controllerFunctions.stemEqPossible(stemEqRow.modelData)

                    FormButton {
                        Layout.preferredHeight: 44
                        Layout.preferredWidth: 150
                        text: stemEqRow.modelData.stemEqButton ? controllerFunctions.tr("Change button", "Cambia tasto") : controllerFunctions.tr("Choose button", "Scegli tasto")

                        onClicked: ApplicationWindow.window.chooseStemEqButton(stemEqRow.modelData)
                    }
                    FormButton {
                        Layout.preferredHeight: 44
                        Layout.preferredWidth: 110
                        text: controllerFunctions.tr("Remove", "Togli")
                        visible: stemEqRow.modelData.stemEqButton

                        onClicked: stemEqRow.modelData.clearStemEqButton()
                    }
                }
            }
        }
    }
    ControllerFunctions {
        id: controllerFunctions
    }
}
