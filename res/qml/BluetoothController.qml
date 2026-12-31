import QtQuick
import QtQuick.Layouts
import Mixxx 1.0 as Mixxx
import "." as Skin
import "Theme"

// Dashboard > Controllers (Android): a DJ controller over Bluetooth instead of the cable. Says
// plainly what the cable does better: with the DDJ-FLX4 the sound card works only over USB.
Rectangle {
    id: root

    readonly property bool italian: Qt.locale().name.startsWith("it")
    readonly property string status: Mixxx.BluetoothMidi.state
    readonly property bool searching: root.status === "scanning" || root.status === "waiting"

    function tr(enText, itText) {
        return root.italian ? itText : enText;
    }

    border.color: Theme.deckLineColor
    border.width: 1
    color: Theme.darkGray3
    implicitHeight: content.implicitHeight + 24
    radius: Theme.radiusLarge

    ColumnLayout {
        id: content

        anchors.left: parent.left
        anchors.margins: 12
        anchors.right: parent.right
        anchors.top: parent.top
        spacing: 8

        RowLayout {
            Layout.fillWidth: true
            spacing: 10

            ColumnLayout {
                Layout.fillWidth: true
                spacing: Theme.spacingXS

                Text {
                    Layout.fillWidth: true
                    color: Theme.white
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontSizeBody + 1
                    font.weight: Theme.weightLabel
                    text: root.tr("Controller over Bluetooth", "Console via Bluetooth")
                    wrapMode: Text.WordWrap
                }
                Text {
                    Layout.fillWidth: true
                    color: root.status === "connected" ? Theme.green : Theme.textSecondaryColor
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontSizeSmall + 1
                    text: {
                        const name = Mixxx.BluetoothMidi.deviceName;
                        switch (root.status) {
                        case "scanning":
                            return root.tr("Searching… switch the controller on and keep it close", "Cerco… accendi la console e tienila vicina");
                        case "waiting":
                            return root.tr("Waiting for %1", "Aspetto %1").arg(name);
                        case "connecting":
                            return root.tr("Connecting %1…", "Collego %1…").arg(name);
                        case "connected":
                            return root.tr("%1 connected", "%1 collegata").arg(name);
                        }
                        switch (Mixxx.BluetoothMidi.error) {
                        case "denied":
                            return root.tr("Android did not give the permission for nearby devices: allow it in the settings of the app", "Android non ha dato il permesso per i dispositivi vicini: attivalo nelle impostazioni dell'app");
                        case "off":
                            return root.tr("Bluetooth is off: switch it on and search again", "Il Bluetooth è spento: accendilo e cerca di nuovo");
                        case "lost":
                            return root.tr("Connection lost: switch the controller on and search again", "Collegamento perso: accendi la console e cerca di nuovo");
                        case "notfound":
                            return root.tr("No controller found. It must be on and not connected to another phone", "Nessuna console trovata. Deve essere accesa e non collegata a un altro telefono");
                        case "cable":
                            return root.tr("It is already connected with the cable, which works better", "È già collegata con il cavo, che funziona meglio");
                        case "failed":
                            return root.tr("It did not connect: switch the controller off and on, then search again", "Non si è collegata: spegni e riaccendi la console, poi cerca di nuovo");
                        }
                        return Mixxx.BluetoothMidi.devices.length > 0 ? root.tr("Choose your controller", "Scegli la tua console") : root.tr("Not connected", "Non collegata");
                    }
                    wrapMode: Text.WordWrap
                }
            }
            Skin.Button {
                activeColor: Theme.white
                highlight: root.status === "idle"
                implicitHeight: 44
                implicitWidth: 116
                text: {
                    if (root.searching)
                        return root.tr("STOP", "FERMA");
                    if (root.status === "connected" || root.status === "connecting")
                        return root.tr("DISCONNECT", "SCOLLEGA");
                    return root.tr("SEARCH", "CERCA");
                }

                onClicked: {
                    if (root.searching)
                        Mixxx.BluetoothMidi.stopScan();
                    else if (root.status === "connected" || root.status === "connecting")
                        Mixxx.BluetoothMidi.disconnectDevice();
                    else
                        Mixxx.BluetoothMidi.scan();
                }
            }
        }
        // The controllers found: a tap connects
        Repeater {
            model: root.status === "scanning" || root.status === "idle" ? Mixxx.BluetoothMidi.devices : []

            Skin.DashboardAction {
                required property var modelData

                Layout.fillWidth: true
                subtitle: root.tr("Tap to connect", "Tocca per collegarla")
                title: modelData.name

                onClicked: Mixxx.BluetoothMidi.connectDevice(modelData.address)
            }
        }
        // A controller used once is searched at every start: it can be forgotten also while it is away
        Skin.DashboardAction {
            Layout.fillWidth: true
            subtitle: root.tr("The app no longer searches for it at the start", "L'app non la cerca più all'avvio")
            title: root.tr("Forget %1", "Dimentica %1").arg(Mixxx.BluetoothMidi.savedName)
            visible: Mixxx.BluetoothMidi.savedName !== "" && (root.status === "idle" || root.status === "waiting")

            onClicked: Mixxx.BluetoothMidi.disconnectDevice()
        }
        Text {
            Layout.fillWidth: true
            color: Theme.textMutedColor
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontSizeSmall
            text: root.tr("The cable is still the better choice: it is quicker, and the sound card and the headphones of a DDJ-FLX4 work only over USB. Over Bluetooth the sound comes from the phone, or from a Bluetooth speaker, and the controller needs a power supply on its USB port.", "Il cavo resta la scelta migliore: è più pronto, e la scheda audio e le cuffie di una DDJ-FLX4 funzionano solo via USB. Via Bluetooth il suono esce dal telefono, o da una cassa Bluetooth, e la console va alimentata dalla sua porta USB.")
            wrapMode: Text.WordWrap
        }
    }
}
