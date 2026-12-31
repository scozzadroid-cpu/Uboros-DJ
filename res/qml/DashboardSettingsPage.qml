import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Mixxx 1.0 as Mixxx
import "." as Skin
import "Theme"

// A page of the settings (Settings/<section>.qml: SoundHardware, Controller, Interface) inside the
// Android hub: the same pages as the Settings popup of the desktop interface, without the popup
// (no category list that does not fit, no way back). Built only when the page is opened.
Item {
    id: root

    // File name in Settings/ without .qml
    property string section: "SoundHardware"

    readonly property var pageItem: loader.item
    readonly property var tabs: pageItem && pageItem.tabs ? pageItem.tabs : []
    readonly property int selectedIndex: pageItem && pageItem.selectedIndex !== undefined ? pageItem.selectedIndex : 0

    // With the phone held sideways the blocks above the page can fill the screen: everything
    // scrolls then, and the page keeps a height it can be used in. The buttons act on the
    // click: a finger that scrolls must not change the volume
    Flickable {
        id: flick

        anchors.fill: parent
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        contentHeight: column.height
        contentWidth: width

        ScrollIndicator.vertical: ScrollIndicator {
        }

    ColumnLayout {
        id: column

        height: Math.max(flick.height, implicitHeight)
        spacing: 6
        width: flick.width

        // Tabs of the page (e.g. engine / delays), as buttons that fit a phone
        Flow {
            Layout.fillWidth: true
            spacing: 6
            visible: root.tabs.length > 0

            Repeater {
                model: root.tabs

                Skin.Button {
                    required property int index
                    required property string modelData

                    activeColor: Theme.white
                    checked: root.selectedIndex === index
                    implicitHeight: 40
                    implicitWidth: Math.max(96, label.implicitWidth + 28)
                    text: modelData

                    onClicked: root.pageItem.selectedIndex = index

                    Text {
                        id: label
                        visible: false
                        text: parent.text
                        font.pixelSize: 14
                    }
                }
            }
        }
        Skin.BluetoothController {
            Layout.fillWidth: true
            visible: root.section === "Controller" && Mixxx.BluetoothMidi.supported
        }
        // DDJ-FLX4: SMART CFX as a switch (the mapping has no settings of its own)
        Skin.DashboardToggle {
            readonly property bool italian: Qt.locale().name.startsWith("it")

            Layout.fillWidth: true
            on: Mixxx.Config.stemLock
            subtitle: italian ? "Un click su SMART CFX accende la modalità stem (le manopole EQ diventano i volumi degli stem) su entrambi i deck e resta accesa finché lo premi di nuovo: così le due mani girano insieme i due canali. Il doppio click rimette gli stem al 100% senza cambiare la modalità. Spento: SMART CFX funziona solo finché lo tieni premuto" : qsTr("One click on SMART CFX turns the stem mode on (the EQ knobs become the stem volumes) for both decks and it stays on until you press it again, so both hands can turn both channels. A double click puts the stems back to 100% without changing the mode. Off: SMART CFX works only while you hold it")
            title: italian ? "SMART CFX: modalità stem bloccata" : qsTr("SMART CFX: stem mode locked")
            visible: root.section === "Controller"

            onSwitched: value => Mixxx.Config.stemLock = value
        }
        // Android: main on a Bluetooth speaker, headphones on the DJ controller
        // delayed like the speaker (SoundManager::effectiveConfig)
        ColumnLayout {
            id: bluetoothBlock

            readonly property bool italian: Qt.locale().name.startsWith("it")
            // Name of the connected speaker, read again when one connects
            property string speakerName: ""
            readonly property int delayMs: Math.round(bluetoothDelay.value)

            function refreshName() {
                bluetoothBlock.speakerName = Mixxx.SoundManager.bluetoothOutputName();
            }
            function nudge(ms) {
                // A manual delay: the measurements no longer change it
                bluetoothAuto.value = 0;
                bluetoothDelay.value = Math.max(0, Math.min(500, bluetoothDelay.value + ms));
            }

            Layout.fillWidth: true
            spacing: 6
            visible: root.section === "SoundHardware" && Qt.platform.os === "android"

            Component.onCompleted: refreshName()
            onVisibleChanged: if (visible) refreshName()

            Mixxx.ControlProxy {
                id: bluetoothMain

                group: "[SoundManager]"
                key: "bluetooth_main"
            }
            Mixxx.ControlProxy {
                id: bluetoothAvailable

                group: "[SoundManager]"
                key: "bluetooth_available"

                onValueChanged: bluetoothBlock.refreshName()
            }
            Mixxx.ControlProxy {
                id: bluetoothActive

                group: "[SoundManager]"
                key: "bluetooth_active"

                onValueChanged: bluetoothBlock.refreshName()
            }
            Mixxx.ControlProxy {
                id: bluetoothDelay

                group: "[SoundManager]"
                key: "bluetooth_delay_ms"
            }
            Mixxx.ControlProxy {
                id: bluetoothAuto

                group: "[SoundManager]"
                key: "bluetooth_delay_auto"
            }
            Skin.DashboardToggle {
                Layout.fillWidth: true
                on: bluetoothMain.value > 0
                subtitle: bluetoothBlock.italian ? "Quando una cassa Bluetooth è collegata al telefono, il master suona lì; le cuffie restano sul controller, ritardate quanto la cassa così il preascolto resta a tempo con quello che sente la pista (ritardo misurato da solo). Il Bluetooth arriva 150-300 ms dopo: CUE e jog in cuffia si sentono in ritardo. Il volume della cassa è il volume multimediale del telefono. Se la cassa si scollega il master torna sul controller" : qsTr("When a Bluetooth speaker is connected to the phone, the main plays there; the headphones stay on the controller, delayed as much as the speaker so the cue stays in time with what the room hears (delay measured by itself). Bluetooth arrives 150-300 ms late: CUE and jog sound late in the headphones. The speaker volume is the media volume of the phone. If the speaker disconnects the main goes back to the controller")
                title: bluetoothBlock.italian ? "Master sulla cassa Bluetooth" : qsTr("Main on the Bluetooth speaker")

                onSwitched: value => bluetoothMain.value = value ? 1 : 0
            }
            // State and fine tuning of the headphone delay
            ColumnLayout {
                Layout.fillWidth: true
                Layout.leftMargin: Theme.spacingXL
                Layout.rightMargin: Theme.spacingXL
                spacing: 8
                visible: bluetoothMain.value > 0

                Text {
                    Layout.fillWidth: true
                    color: bluetoothActive.value > 0 ? Theme.textSecondaryColor : Theme.textMutedColor
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontSizeSmall
                    text: {
                        const it = bluetoothBlock.italian;
                        const name = bluetoothBlock.speakerName;
                        if (bluetoothActive.value > 0) {
                            const how = bluetoothAuto.value > 0 ? (it ? "misurato" : "measured") : (it ? "a mano" : "manual");
                            return (it ? "Master su " : "Main on ") + (name || "Bluetooth") + (it ? " · cuffie in ritardo di " : " · headphones delayed by ") + bluetoothBlock.delayMs + " ms (" + how + ")";
                        }
                        if (name !== "") {
                            return name + (it ? " collegata: il master passa lì tra un attimo" : " connected: the main moves there in a moment");
                        }
                        return it ? "Nessuna cassa Bluetooth collegata: collegala dalle impostazioni Bluetooth di Android" : qsTr("No Bluetooth speaker connected: connect it in the Bluetooth settings of Android");
                    }
                    wrapMode: Text.WordWrap
                }
                // On their own line: beside the text they left it a few words wide
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    visible: bluetoothActive.value > 0

                    Skin.Button {
                        activeColor: Theme.white
                        implicitHeight: 40
                        implicitWidth: 56
                        text: "−10"

                        onClicked: bluetoothBlock.nudge(-10)
                    }
                    Skin.Button {
                        activeColor: Theme.white
                        implicitHeight: 40
                        implicitWidth: 56
                        text: "+10"

                        onClicked: bluetoothBlock.nudge(10)
                    }
                    Skin.Button {
                        activeColor: Theme.white
                        implicitHeight: 40
                        implicitWidth: 84
                        text: bluetoothBlock.italian ? "MISURA" : qsTr("MEASURE")

                        // 0 then 1: a change is what starts a measurement
                        onClicked: {
                            bluetoothAuto.value = 0;
                            bluetoothAuto.value = 1;
                        }
                    }
                    Item {
                        Layout.fillWidth: true
                    }
                }
            }
            // Volume of the main on the speaker: the MASTER LEVEL knob of the controller
            // works on the controller's own output only
            RowLayout {
                id: bluetoothVolume

                // Up to 100% (parameter 0.5 = 0 dB), never louder than the mix
                readonly property int percent: Math.round(Math.min(1, mainGain.parameter * 2) * 100)

                function change(step) {
                    mainGain.parameter = Math.max(0, Math.min(100, percent + step)) / 200;
                }

                Layout.fillWidth: true
                Layout.leftMargin: Theme.spacingXL
                Layout.rightMargin: Theme.spacingXL
                spacing: 8
                visible: bluetoothActive.value > 0

                Mixxx.ControlProxy {
                    id: mainGain

                    group: "[Master]"
                    key: "gain"
                }
                Text {
                    Layout.fillWidth: true
                    color: Theme.textSecondaryColor
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontSizeSmall
                    text: (bluetoothBlock.italian ? "Volume del master sulla cassa: " : "Main volume on the speaker: ") + bluetoothVolume.percent + "%"
                    wrapMode: Text.WordWrap
                }
                Skin.Button {
                    activeColor: Theme.white
                    implicitHeight: 40
                    implicitWidth: 56
                    text: "−5"

                    onClicked: bluetoothVolume.change(-5)
                }
                Skin.Button {
                    activeColor: Theme.white
                    implicitHeight: 40
                    implicitWidth: 56
                    text: "+5"

                    onClicked: bluetoothVolume.change(5)
                }
            }
        }
        Mixxx.SettingParameterManager {
            Layout.fillHeight: true
            Layout.fillWidth: true
            Layout.minimumHeight: 240

            Loader {
                id: loader

                anchors.fill: parent
                source: "Settings/" + root.section + ".qml"
            }
        }
    }
    }
}
