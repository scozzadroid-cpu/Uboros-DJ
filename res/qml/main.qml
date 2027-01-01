import "." as Skin
import Mixxx 1.0 as Mixxx
import QtQuick 2.12
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Qt5Compat.GraphicalEffects
import "Theme"

ApplicationWindow {
    id: root

    // Phones: draw edge to edge (camera hole side, hidden system bars)
    flags: Qt.platform.os === "android" ? (Qt.Window | Qt.ExpandedClientAreaHint) : Qt.Window
    // Qt 6.9 pads the content by the safe area (84 px band on the camera
    // hole side): use the whole width, the hole is a small dot
    leftPadding: 0
    rightPadding: 0
    topPadding: 0
    bottomPadding: 0

    property alias maximizeLibrary: maximizeLibraryButton.checked
    property alias show4decks: show4DecksButton.checked
    property alias showEffects: showEffectsButton.checked
    property alias showSamplers: showSamplersButton.checked
    property alias showMixer: showMixerButton.checked
    // Phones / small tablets: the desktop layout needs ~1000 px of height.
    readonly property bool compact: height < 700
    readonly property bool isAndroid: Qt.platform.os === "android"
    // Android tablet: the short side of the screen is >= 600 dp (Qt sizes
    // are already in dp). Tablets get the big layout, any orientation, and
    // the 4 decks like a desktop.
    readonly property bool isTablet: isAndroid && Math.min(Screen.width, Screen.height) >= 600
    // Large screens (desktop, 4K, big tablets): everything gets a bit more room
    readonly property bool large: height >= 1200
    // Narrow window (portrait phone): popups must fit the width
    readonly property bool narrow: width < 1000
    // Portrait start screen on phones when no DJ controller is connected.
    // The DJ view (decks, waveforms, library) is hidden meanwhile, so it
    // does not render at all.
    property bool dashboardMode: false
    // The user chose the DJ view without a controller: do not switch back
    property bool dashboardDismissed: false
    // Opened from the toolbar: stays open with a controller connected
    property bool dashboardByUser: false
    readonly property int controllerCount: Mixxx.ControllerManager.knownDevices.length + Mixxx.ControllerManager.unknownDevices.length

    // Phones turn when the DJ view (landscape) and the Dashboard (portrait) swap: the window
    // is resized and laid out several times, which showed a broken frame for 1-2 s. A plain
    // dark cover hides it until the size has been the same for a moment (nothing animated).
    property bool orientationChanging: false
    function beginOrientationChange() {
        if (isAndroid && !isTablet) {
            orientationChanging = true;
            orientationSettle.restart();
        }
    }
    onWidthChanged: if (orientationChanging)
        orientationSettle.restart()
    onHeightChanged: if (orientationChanging)
        orientationSettle.restart()
    // Android: the controller used last over Bluetooth is searched at the start, unless one is
    // connected with the cable (BluetoothMidi.java looks, now and while it searches)
    Timer {
        interval: 5000
        running: root.isAndroid
        onTriggered: Mixxx.BluetoothMidi.reconnect()
    }
    // A search that ends without the controller, at the start or after a lost link: the
    // Dashboard says why, the DJ view says that nothing is searching any more
    property string bluetoothState: "idle"
    Connections {
        target: root.isAndroid ? Mixxx.BluetoothMidi : null

        function onStatusChanged() {
            const ended = root.bluetoothState !== "idle" && Mixxx.BluetoothMidi.state === "idle";
            root.bluetoothState = Mixxx.BluetoothMidi.state;
            if (ended && !root.dashboardMode && ["notfound", "failed", "off"].includes(Mixxx.BluetoothMidi.error))
                root.showNotice(qsTr("The Bluetooth controller is not connected. Search for it again in the Dashboard, under Controllers."), true);
        }
    }
    Timer {
        id: orientationSettle

        interval: 500

        onTriggered: root.orientationChanging = false
    }

    function enterDjView() {
        beginOrientationChange();
        dashboardMode = false;
        Mixxx.Config.setScreenOrientation(isTablet ? Mixxx.Config.ScreenOrientation.Any : Mixxx.Config.ScreenOrientation.Landscape);
    }
    // The Dashboard of the phone: portrait, but with a controller connected the phone sits
    // in its dock beside it, horizontal: the Dashboard stays horizontal (side list + page),
    // so it can be read without taking the phone out
    function dashboardOrientation() {
        if (isTablet)
            return Mixxx.Config.ScreenOrientation.Any;
        return controllerCount > 0 ? Mixxx.Config.ScreenOrientation.Landscape : Mixxx.Config.ScreenOrientation.Portrait;
    }
    function enterDashboard() {
        beginOrientationChange();
        dashboardMode = true;
        Mixxx.Config.setScreenOrientation(dashboardOrientation());
    }

    // A deck is playing: the DJ view stays, whatever happens to the controller
    readonly property bool deckPlaying: deck1Play.value > 0 || deck2Play.value > 0 || deck3Play.value > 0 || deck4Play.value > 0
    property bool controllerLost: false

    Mixxx.ControlProxy {
        id: deck1Play

        group: "[Channel1]"
        key: "play"
    }
    Mixxx.ControlProxy {
        id: deck2Play

        group: "[Channel2]"
        key: "play"
    }
    Mixxx.ControlProxy {
        id: deck3Play

        group: "[Channel3]"
        key: "play"
    }
    Mixxx.ControlProxy {
        id: deck4Play

        group: "[Channel4]"
        key: "play"
    }

    // What the controller just connected cannot do (read from its mapping): said once per
    // connection, a little later because the mapping is loaded after the device appears
    property int controllerCountBefore: 0
    Timer {
        id: missingFunctionsTimer

        property var stemEqAsked: []

        interval: 4000
        onTriggered: {
            const devices = (Mixxx.ControllerManager.knownDevices || []).concat(Mixxx.ControllerManager.unknownDevices || []);
            const texts = [];
            let choose = null;
            for (const device of devices) {
                const possible = controllerFunctions.stemEqPossible(device) && !device.stemEqButton;
                const missing = controllerFunctions.missingIds(device);
                // The choice of the button says already what to do without stem buttons
                if (!(possible && missing.length === 1 && missing[0] === "stems"))
                    texts.push(controllerFunctions.notice(device));
                // The button that switches EQ and stems: which one to choose, at every start
                // until there is one; which one it is, the first time only
                if (possible) {
                    if (!stemEqAsked.includes(device.name)) {
                        stemEqAsked.push(device.name);
                        texts.push(controllerFunctions.stemEqText(device));
                        choose = choose || device;
                    }
                } else if (controllerFunctions.stemEqText(device) !== "" && device.firstStemEqNotice()) {
                    texts.push(controllerFunctions.stemEqText(device));
                }
            }
            const text = texts.filter(text => text !== "").join("\n");
            if (text === "")
                return;
            if (choose)
                notice.ask(text, controllerFunctions.tr("Choose", "Scegli"), () => root.chooseStemEqButton(choose));
            else
                root.showNotice(text, true);
        }
    }
    Skin.ControllerFunctions {
        id: controllerFunctions
    }
    // The next button pressed on the controller switches its EQ knobs between EQ and stems
    property var stemEqDevice: null
    function chooseStemEqButton(device) {
        stemEqDevice = device;
        device.learnStemEqButton();
        notice.ask(controllerFunctions.tr("Press the button on %1. What it did before, it will not do any more.", "Premi il tasto su %1. Quello che faceva prima non lo farà più.").arg(device.name), controllerFunctions.tr("Cancel", "Annulla"), null);
    }
    Connections {
        function onStemEqButtonChanged() {
            const device = root.stemEqDevice;
            root.stemEqDevice = null;
            if (!device || !device.stemEqButton)
                return;
            device.firstStemEqNotice();
            root.showNotice(controllerFunctions.stemEqText(device), false);
        }

        target: root.stemEqDevice
    }

    onControllerCountChanged: {
        if (controllerCount > controllerCountBefore && !controllerLost)
            missingFunctionsTimer.restart();
        controllerCountBefore = controllerCount;
        if (controllerLost && controllerCount > 0) {
            controllerLost = false;
            showNotice(qsTr("The controller is back."), false);
        }
        // Lost in the middle of a set (a cable, or Bluetooth out of range): no jump to the
        // portrait Dashboard, the screen has everything to go on
        if (isAndroid && !dashboardMode && controllerCount === 0 && deckPlaying) {
            controllerLost = true;
            showNotice(qsTr("Controller lost. The music goes on: use the screen, the mixer button is at the top left."), true);
            return;
        }
        // Controller plugged in while on the dashboard: go to the DJ view
        if (dashboardMode && controllerCount > 0 && !dashboardByUser)
            enterDjView();
        // Controller unplugged: back to the dashboard, unless the user
        // explicitly chose the DJ view without a controller
        else if (isAndroid && !dashboardMode && !dashboardDismissed && controllerCount === 0 && startupCheck.done)
            enterDashboard();
        // Dashboard kept open by the user: landscape in the dock with a
        // controller, portrait without, as when it is opened
        else if (dashboardMode) {
            beginOrientationChange();
            Mixxx.Config.setScreenOrientation(dashboardOrientation());
        }
    }

    // Controllers are enumerated (and hot-plugged on Android) shortly after
    // startup: decide only after a short grace period.
    Timer {
        id: startupCheck

        property bool done: false

        interval: 2500
        running: root.isAndroid
        repeat: false

        onTriggered: {
            done = true;
            if (root.controllerCount === 0)
                root.enterDashboard();
        }
    }
    // In compact mode the decks are shown minimized (info bar only) unless
    // the on-screen mixer is requested; a hardware controller does the rest.
    readonly property bool decksMinimized: maximizeLibrary || (compact && !showMixer)
    readonly property int waveformCount: show4decks ? 4 : 2
    // "Waveform view" (compact only): library hidden, the waveforms take all
    // the height left. Toggled by [Skin],show_library (FLX4 SHIFT + BROWSE press or
    // the "Waves" toolbar button).
    readonly property bool waveformView: compact && !showMixer && !maximizeLibrary && showLibraryControl.value === 0
    // Interface profiles Club and Stack ("uboros": always false, the original
    // layout): compact DJ view with the waveforms shown. The overview of each
    // deck moves onto its waveform (WaveformDisplay.qml) and the deck rows
    // change: Club has them without the overview, Stack has none and shows the
    // info of the decks over the waveforms. With the library maximized or the
    // on-screen mixer there are no waveforms, the decks are the original ones.
    readonly property bool profileWaves: compact && !showMixer && !maximizeLibrary && (Theme.isClub || Theme.isStack)
    // Interface profile Stage: its own layout (StageLayout.qml) in the compact
    // two-deck DJ view. The Play page is the waveform view (library hidden), the
    // Browse page the library view; the waveforms of the Column and the sampler
    // and effect rows give way to it. With the on-screen mixer, the maximized
    // library or four decks the original views are used, and also in a window
    // smaller than the fixed sizes of its columns and panels need (about
    // 780 x 388 dp; the phone it was made for has 873 x 392).
    readonly property bool stageFits: compact && Theme.isStage && width >= 780 && height >= 388
    readonly property bool stageActive: stageFits && !showMixer && !maximizeLibrary && !show4decks
    readonly property bool stagePlay: stageActive && showLibraryControl.value === 0
    // The Browse page of Stage: the library fills the screen under the toolbar and the two deck
    // panels of the Play page sit under it (StageBrowsePanels.qml), instead of the big deck cards
    readonly property bool stageBrowse: stageActive && !stagePlay
    readonly property int waveOverviewHeight: profileWaves ? Theme.waveOverviewHeight : 0
    readonly property bool deckRowsHidden: profileWaves && Theme.isStack
    readonly property real waveformHeight: {
        if (!compact)
            return large ? Math.min(220, Math.floor(height * 0.12)) : 120;
        // On-screen mixer on a phone: the library is hidden, so the height the
        // mixer leaves free goes to the waveforms (it was an empty band); none
        // when there is not enough left for them
        if (showMixer) {
            const used = toolbar.height + decks12.height
                    + (crossfader.visible ? crossfader.height : 0)
                    + (decks34.visible ? decks34.height : 0)
                    + (samplers.visible ? samplers.height : 0)
                    + (effects.visible ? effects.height : 0);
            const each = Math.floor((height - used) / waveformCount);
            return each >= 48 ? each : 0;
        }
        if (waveformView) {
            // Everything in the Column except the waveforms themselves
            const others = toolbar.height + (deckRowsHidden ? 0 : decks12.height)
                    + (crossfader.visible ? crossfader.height : 0)
                    + (decks34.visible ? decks34.height : 0)
                    + (samplers.visible ? samplers.height : 0)
                    + (effects.visible ? effects.height : 0);
            return Math.max(32, Math.floor((height - others) / waveformCount));
        }
        // Share ~26% of the window between the visible waveforms, the
        // library needs the rest. Club: the same, plus the overview strip of
        // each waveform (the deck row is 31 dp shorter); Stack: x1.25, up to
        // 150 dp, plus the strip.
        if (profileWaves)
            return Math.max(32, Math.min(Theme.waveHeightMax, Math.floor(height * 0.26 * Theme.waveHeightScale / waveformCount))) + waveOverviewHeight;
        return Math.max(32, Math.min(120, Math.floor(height * 0.26 / waveformCount)));
    }

    // Black while the screen is off: OLED pixels really off
    color: screenAsleep ? "black" : Theme.backgroundColor
    // Do not open bigger than the screen (laptops 1366x768, 1280x800)
    height: Math.min(1080, Screen.desktopAvailableHeight > 0 ? Screen.desktopAvailableHeight : 1080)
    minimumHeight: isAndroid ? 0 : 480
    minimumWidth: isAndroid ? 0 : 640

    Mixxx.ControlProxy {
        id: showLibraryControl

        group: "[Skin]"
        key: "show_library"

        // Library and Mixer buttons switch the waveform view off
        onValueChanged: (value) => {
            if (value === 0 && root.compact) {
                root.showMixer = false;
                root.maximizeLibrary = false;
            }
        }
    }
    visible: true
    // Android: the Back gesture must never close the app in the middle of a
    // set (the pages that have a way back take the key themselves)
    onClosing: close => {
        if (Qt.platform.os === "android")
            close.accepted = false;
    }
    width: Math.min(1920, Screen.desktopAvailableWidth > 0 ? Screen.desktopAvailableWidth : 1920)

    // ------------------------------------------------------------- OLED care
    // Burn-in protection: dimmer whites (Theme) and the whole view moved by
    // up to 2 px every 3 minutes, around a small square. A transform changed
    // once every few minutes costs one scene graph update, nothing per frame.
    readonly property bool burnInProtection: Mixxx.Config.burnInProtection
    readonly property var orbitSteps: [[0, 0], [2, 0], [2, 2], [0, 2], [-2, 2], [-2, 0], [-2, -2], [0, -2], [2, -2]]
    property int orbitIndex: 0
    readonly property int orbitX: burnInProtection ? orbitSteps[orbitIndex][0] : 0
    readonly property int orbitY: burnInProtection ? orbitSteps[orbitIndex][1] : 0
    // Screen off when idle: black and nothing drawn (audio goes on); the
    // DJ controller or a touch wakes it (that touch presses nothing)
    readonly property bool screenAsleep: Mixxx.Config.screenAsleep

    Binding {
        target: Theme
        property: "dimWhites"
        value: root.burnInProtection
    }
    // Interface profile ("uboros", "club", "stack"): palette and waveform
    // colors in Theme follow it at once, no restart
    readonly property string interfaceProfile: Mixxx.Config.interfaceProfile

    Binding {
        target: Theme
        property: "profile"
        value: root.interfaceProfile
    }
    Timer {
        interval: 3 * 60 * 1000
        repeat: true
        running: root.burnInProtection

        onTriggered: root.orbitIndex = (root.orbitIndex + 1) % root.orbitSteps.length
    }
    Timer {
        id: screenOffTimer

        interval: Math.max(1, Mixxx.Config.screenOffMinutes) * 60 * 1000
        repeat: false
        // Performance mode: the screen never goes off for inactivity
        running: Mixxx.Config.screenOffMinutes > 0 && !root.screenAsleep && !(perfModeControl.value > 0)

        onTriggered: Mixxx.Config.screenAsleep = true
    }
    Connections {
        target: Mixxx.Config

        // restart() starts the timer whatever its "running" says: with
        // "never" (0, counted as 1 minute) or in performance mode the screen
        // went dark all the same
        function rearm() {
            if (Mixxx.Config.screenOffMinutes > 0 && !(perfModeControl.value > 0))
                screenOffTimer.restart();
            else
                screenOffTimer.stop();
        }
        function onUserActivity() {
            Mixxx.Config.screenAsleep = false;
            rearm();
        }
        function onScreenOffMinutesChanged() {
            rearm();
        }
    }

    Column {
        id: content
        visible: !root.dashboardMode && !root.screenAsleep
        transform: Translate {
            x: root.orbitX
            y: root.orbitY
        }
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top

        move: Transition {
            NumberAnimation {
                duration: 150
                properties: "x,y"
            }
        }

        Rectangle {
            id: toolbar
            color: Theme.toolbarBackgroundColor
            height: root.compact ? 40 : 36
            radius: Theme.isStage ? 0 : 1
            width: parent.width

            // Hairline under the bar: separates it from the decks without a bevel
            // (Stage: a black line of 2 dp, like the gaps between the zones of the screen)
            Rectangle {
                anchors.bottom: parent.bottom
                anchors.left: parent.left
                anchors.right: parent.right
                color: Theme.isStage ? Theme.stageBlack : Theme.dividerColor
                height: Theme.isStage ? 2 : 1
            }

            // Drag the bar down: the quick settings (as the notification shade of Android;
            // a swipe that starts on the bar, not on the edge of the screen, which is the system's)
            DragHandler {
                enabled: root.isAndroid
                target: null
                xAxis.enabled: false

                onActiveChanged: {
                    if (!active && translation.y > 24)
                        quickPanel.open();
                }
            }

            RowLayout {
                anchors.fill: parent
                // Stage: closer together (the buttons are wider with their larger text)
                spacing: Theme.isStage ? 2 : 5

                Skin.Button {
                    id: show4DecksButton
                    // Stage: the flat look of the toolbar (Button.qml)
                    flat: Theme.isStage
                    // Toolbar: the whole height of the bar is the touch target,
                    // the drawn button is a little smaller
                    Layout.fillHeight: true
                    visualHeight: 28
                    activeColor: Theme.white
                    checkable: true
                    text: "4 Decks"
                    // Two decks on the phone (FLX4): no room for four
                    visible: !root.isAndroid || (root.isTablet && !root.compact)
                }
                Skin.Button {
                    id: maximizeLibraryButton
                    flat: Theme.isStage
                    Layout.fillHeight: true
                    visualHeight: 28
                    activeColor: Theme.white
                    checkable: true
                    // A symbol instead of the name: room in the toolbar
                    implicitWidth: 46
                    text: ""
                    Accessible.name: "Library"

                    Skin.ToolbarIcon {
                        anchors.centerIn: parent
                        color: maximizeLibraryButton.foregroundColor
                        kind: "library"
                    }

                    // In compact mode Library and Mixer share the same space
                    onCheckedChanged: {
                        if (checked && root.compact) {
                            root.showMixer = false;
                            showLibraryControl.value = 1;
                        }
                    }
                }
                Skin.Button {
                    id: showEffectsButton
                    flat: Theme.isStage
                    Layout.fillHeight: true
                    visualHeight: 28
                    activeColor: Theme.white
                    checkable: true
                    text: "Effects"
                    // Kept in the program but not shown for now: reserved for later
                    visible: false
                }
                Skin.Button {
                    id: showSamplersButton
                    flat: Theme.isStage
                    Layout.fillHeight: true
                    visualHeight: 28
                    activeColor: Theme.white
                    checkable: true
                    text: "Sampler"
                    // Kept in the program but not shown for now: reserved for later
                    visible: false
                }
                Skin.Button {
                    id: showMixerButton
                    flat: Theme.isStage
                    Layout.fillHeight: true
                    visualHeight: 28
                    activeColor: Theme.white
                    checkable: true
                    implicitWidth: 46
                    text: ""
                    Accessible.name: "Mixer"
                    visible: root.compact

                    Skin.ToolbarIcon {
                        anchors.centerIn: parent
                        color: showMixerButton.foregroundColor
                        kind: "mixer"
                    }

                    onCheckedChanged: {
                        if (checked) {
                            root.maximizeLibrary = false;
                            showLibraryControl.value = 1;
                        }
                    }
                }
                Skin.Button {
                    id: waveformViewButton
                    flat: Theme.isStage
                    Layout.fillHeight: true
                    visualHeight: 28
                    activeColor: Theme.white
                    checked: root.waveformView
                    implicitWidth: 46
                    text: ""
                    Accessible.name: "Waves"
                    visible: root.compact

                    Skin.ToolbarIcon {
                        anchors.centerIn: parent
                        color: waveformViewButton.foregroundColor
                        kind: "waves"
                    }

                    onClicked: showLibraryControl.value = showLibraryControl.value === 0 ? 1 : 0
                }
                Skin.Button {
                    id: autoMixButton
                    flat: Theme.isStage
                    Layout.fillHeight: true
                    visualHeight: 28
                    activeColor: "#4ee04e"
                    checkable: true
                    checked: Mixxx.AutoMix.active
                    text: "Auto Mix"

                    onClicked: Mixxx.AutoMix.active = !Mixxx.AutoMix.active
                    // Long press: from which playlists Auto Mix picks
                    onPressAndHold: autoMixPlaylistPopup.open()

                    Rectangle {
                        // A choice made (not all the tracks of the drives): a green dot
                        // (Stage: the orange of the counters)
                        anchors.right: parent.right
                        anchors.rightMargin: 5
                        anchors.top: parent.top
                        anchors.topMargin: Math.max(2, Math.round((parent.height - 28) / 2)) + 2
                        color: Theme.isStage ? Theme.stageOrange : "#4ee04e"
                        height: 7
                        radius: 4
                        visible: Mixxx.AutoMix.playlists.length > 0
                        width: 7
                    }
                }
                Skin.Button {
                    id: liveStemsButton
                    flat: Theme.isStage
                    Layout.fillHeight: true
                    visualHeight: 28
                    // Separate the stems of every track without stems as
                    // soon as it is loaded (not only on SMART CFX)
                    activeColor: "#c77dff"
                    checkable: true
                    checked: liveStemsControl.value > 0
                    text: "Live Stems"
                    // The separation is only in the Android build: elsewhere
                    // the button would do nothing (ready stem files still play)
                    visible: root.isAndroid

                    onClicked: liveStemsControl.value = liveStemsControl.value > 0 ? 0 : 1

                    Mixxx.ControlProxy {
                        id: liveStemsControl

                        group: "[Stems]"
                        key: "live_stems"
                    }
                }
                Skin.Button {
                    id: perfModeButton
                    flat: Theme.isStage
                    Layout.fillHeight: true
                    visualHeight: 28
                    // Performance mode: waveforms always at full rate, clocks
                    // kept warm, no background analysis. Always off at start.
                    // No text: a speedometer when off, a flame when on (hand
                    // drawn SVGs, no font/emoji needed). The warm active color
                    // gives the ember-colored button fill, see Button.qml
                    Accessible.description: "Waveforms at full rate, no background analysis"
                    Accessible.name: "Full speed"
                    ToolTip.delay: 600
                    ToolTip.text: "Full speed"
                    ToolTip.visible: hovered && !root.isAndroid
                    activeColor: "#ff7a1a"
                    checkable: true
                    checked: perfModeControl.value > 0

                    onClicked: perfModeControl.value = perfModeControl.value > 0 ? 0 : 1

                    Image {
                        // Performance mode off: speedometer
                        anchors.centerIn: parent
                        asynchronous: true
                        height: 18
                        // (Stage: the same symbol in the label gray, not the blue-gray one)
                        source: Theme.isStage ? "images/perf_gauge_stage.svg" : "images/perf_gauge.svg"
                        sourceSize: Qt.size(64, 64)
                        visible: !perfModeButton.checked
                        width: 18
                        z: 1
                    }
                    Image {
                        id: perfFlame
                        // Performance mode on: flame. Only scale/opacity are
                        // animated (the window renders every frame in this
                        // mode anyway); the animation stops when the flame is
                        // hidden (mode off, toolbar hidden)
                        anchors.centerIn: parent
                        asynchronous: true
                        height: 18
                        source: "images/perf_flame.svg"
                        sourceSize: Qt.size(64, 64)
                        transformOrigin: Item.Bottom
                        visible: perfModeButton.checked
                        width: 18
                        z: 1

                        SequentialAnimation {
                            loops: Animation.Infinite
                            running: perfFlame.visible

                            ParallelAnimation {
                                NumberAnimation {
                                    duration: 700
                                    easing.type: Easing.InOutSine
                                    from: 0.94
                                    property: "scale"
                                    target: perfFlame
                                    to: 1.08
                                }
                                NumberAnimation {
                                    duration: 700
                                    easing.type: Easing.InOutSine
                                    from: 0.8
                                    property: "opacity"
                                    target: perfFlame
                                    to: 1
                                }
                            }
                            ParallelAnimation {
                                NumberAnimation {
                                    duration: 700
                                    easing.type: Easing.InOutSine
                                    from: 1.08
                                    property: "scale"
                                    target: perfFlame
                                    to: 0.94
                                }
                                NumberAnimation {
                                    duration: 700
                                    easing.type: Easing.InOutSine
                                    from: 1
                                    property: "opacity"
                                    target: perfFlame
                                    to: 0.8
                                }
                            }
                        }
                    }

                    Mixxx.ControlProxy {
                        id: perfModeControl

                        group: "[Skin]"
                        key: "performance_mode"
                    }
                }
                Text {
                    // What Auto Mix is doing: next track, countdown, mixing.
                    // The slot is whatever the bar leaves free: on the phone that is
                    // about 10 px, and then the text was drawn whole (not elided) behind
                    // BEAT FX, REC, EXPORT and the buttons after them. It is cut to its
                    // slot (clip) and only drawn when the slot can show a readable bit
                    // (opacity, not visible: a hidden item leaves the layout and would
                    // never come back)
                    Layout.fillWidth: true
                    Layout.leftMargin: 8
                    clip: true
                    opacity: width >= 56 ? 1 : 0
                    visible: Mixxx.AutoMix.active
                    text: Mixxx.AutoMix.status
                    color: Theme.isStage ? Theme.stageOrange : "#a6e36b"
                    elide: Text.ElideRight
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.textFontPixelSize - 1
                    verticalAlignment: Text.AlignVCenter
                }
                Item {
                    // Spare space of the toolbar: what the app does in the
                    // background (USB drive, analysis, stems), see BackgroundStatus
                    Layout.fillHeight: true
                    Layout.fillWidth: true
                    visible: !Mixxx.AutoMix.active

                    Skin.BackgroundStatus {
                        anchors.left: parent.left
                        anchors.leftMargin: 8
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                    }
                }
                Skin.BeatFxIndicator {
                    id: beatFxIndicator

                    // Shrinks (down to a minimum) when the toolbar is full, so that
                    // Dashboard and "?" at the right end never go off screen.
                    // fillWidth is what lets it shrink; it never grows past its own size
                    Layout.fillWidth: true
                    Layout.preferredWidth: implicitWidth
                    Layout.maximumWidth: implicitWidth
                    Layout.minimumWidth: 120
                    Layout.rightMargin: 6
                }
                Skin.Button {
                    id: showDevToolsButton
                    flat: Theme.isStage
                    Layout.fillHeight: true
                    visualHeight: 28
                    activeColor: Theme.white
                    checkable: true
                    checked: devToolsLoader.item?.visible ?? false
                    text: "Develop"
                    visible: !root.isAndroid

                    onClicked: {
                        devToolsLoader.active = true;
                        const devToolsWindow = devToolsLoader.item;
                        if (devToolsWindow.visible)
                            devToolsWindow.close();
                        else
                            devToolsWindow.show();
                    }

                    // Created when it is first opened: its table holds every
                    // control of the app (40 MB), also where the button is hidden
                    Loader {
                        id: devToolsLoader

                        active: false
                        sourceComponent: DeveloperToolsWindow {
                            height: 480
                            width: 640
                        }
                    }
                }
                // Recording of the main mix ([Recording], WAV in
                // Music/UborosDJ/Recordings); also from adb, see
                // src/recording/androidrecordingremote.h
                Skin.Button {
                    id: recButton

                    readonly property bool recording: recStatusControl.value >= 1
                    property bool blinkOn: true
                    property double startedAt: 0
                    property int seconds: 0

                    Layout.fillHeight: true
                    visualHeight: 28
                    activeColor: "#ff5a5a"
                    // Stage: the flat look; it keeps the gray fill while it records (no blue: the
                    // blinking red dot below says it, the label turns white)
                    checked: Theme.isStage && recording
                    flat: Theme.isStage
                    flatActiveColor: Theme.stageTab2
                    highlight: !Theme.isStage && recording && blinkOn
                    implicitWidth: recording ? (Theme.isStage ? 84 : 96) : 60
                    text: {
                        if (!recording)
                            return "Rec";
                        const m = Math.floor(seconds / 60);
                        const sec = seconds % 60;
                        return (Theme.isStage ? "" : "\u25CF ") + (m < 10 ? "0" : "") + m + ":" + (sec < 10 ? "0" : "") + sec;
                    }

                    onClicked: {
                        recToggleControl.value = 1;
                        recToggleControl.value = 0;
                    }
                    onRecordingChanged: {
                        startedAt = Date.now();
                        seconds = 0;
                        blinkOn = true;
                    }

                    // Stage: the red dot with the time, blinking, like the recording time of a
                    // stand-alone player's screen (the other profiles have the glyph in the text)
                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        color: Theme.stageRed
                        height: 8
                        radius: 4
                        visible: Theme.isStage && recButton.recording && recButton.blinkOn
                        width: 8
                        x: 8
                    }

                    Mixxx.ControlProxy {
                        id: recStatusControl

                        group: "[Recording]"
                        key: "status"
                    }
                    Mixxx.ControlProxy {
                        id: recToggleControl

                        group: "[Recording]"
                        key: "toggle_recording"
                    }
                    Timer {
                        interval: 500
                        repeat: true
                        running: recButton.recording

                        onTriggered: {
                            recButton.blinkOn = !recButton.blinkOn;
                            recButton.seconds = Math.floor((Date.now() - recButton.startedAt) / 1000);
                        }
                    }
                }
                Skin.Button {
                    id: exportButton
                    flat: Theme.isStage
                    Layout.fillHeight: true
                    visualHeight: 28
                    activeColor: Theme.white
                    text: "Export"

                    onClicked: exportPopup.open()
                }
                Skin.Button {
                    id: showDashboardButton
                    flat: Theme.isStage
                    Layout.fillHeight: true
                    visualHeight: 28
                    activeColor: Theme.white
                    text: "Dashboard"
                    visible: root.isAndroid
                    // The gear: every setting is in the Dashboard (the quick
                    // settings at its top, or dragging this bar down)
                    icon.height: 14
                    icon.source: "images/gear.svg"
                    icon.width: 14

                    onClicked: {
                        root.dashboardByUser = true;
                        root.enterDashboard();
                    }
                }
                // Help: the guided tour again, always visible
                Skin.Button {
                    id: helpButton
                    flat: Theme.isStage
                    Layout.fillHeight: true
                    visualHeight: 28
                    activeColor: Theme.white
                    implicitWidth: 36
                    // Last button of the bar on Android
                    Layout.rightMargin: root.isAndroid ? 8 : 0
                    text: "?"

                    onClicked: tutorial.open()
                }
                Skin.Button {
                    id: showPreferencesButton
                    flat: Theme.isStage
                    Layout.fillHeight: true
                    visualHeight: 28
                    Layout.rightMargin: 8
                    activeColor: Theme.white
                    // Android: the settings are in the Dashboard (the popup and the desktop dialog do not fit a phone)
                    visible: !root.isAndroid
                    checked: settingsLoader.item?.opened ?? false
                    icon.height: 16
                    icon.source: "images/gear.svg"
                    icon.width: 16
                    implicitWidth: 36

                    onClicked: {
                        settingsLoader.active = true;
                        if (!settingsLoader.item.opened) {
                            settingsLoader.item.open();
                        }
                    }
                    onPressAndHold: {
                        Mixxx.PreferencesDialog.show();
                    }
                }
            }
        }
        // The Play page of the Stage profile, deck panels included (the deck row
        // above is hidden then). A Column leaves room for an item that has a size
        // even if it is hidden: so the height is 0 when it is off. It takes all
        // that is left under the toolbar. It stays loaded while the profile is
        // in use and is only hidden on the other views (and in a window or a
        // Dashboard it does not fit): made anew each time it would reset the zoom of
        // the waveforms, as the waveforms of the other interfaces keep theirs.
        Loader {
            id: stageLoader

            active: Theme.isStage
            height: root.stagePlay ? Math.max(0, root.height - toolbar.height) : 0
            source: "StageLayout.qml"
            visible: root.stagePlay
            width: parent.width

            onLoaded: item.host = root
        }
        Skin.WaveformDisplay {
            id: deck3waveform
            group: "[Channel3]"
            height: root.stageActive ? 0 : root.waveformHeight
            infoChips: root.profileWaves && Theme.isStack && root.show4decks
            overviewAbove: Theme.isStack
            overviewHeight: root.waveOverviewHeight
            visible: root.show4decks && !root.maximizeLibrary && root.waveformHeight > 0 && !root.stageActive
            width: root.width

            FadeBehavior on visible  {
                fadeTarget: deck3waveform
            }
        }
        Skin.WaveformDisplay {
            id: deck1waveform
            group: "[Channel1]"
            height: root.stageActive ? 0 : root.waveformHeight
            infoChips: root.profileWaves && Theme.isStack
            overviewAbove: Theme.isStack
            overviewHeight: root.waveOverviewHeight
            visible: !root.maximizeLibrary && root.waveformHeight > 0 && !root.stageActive
            width: root.width

            FadeBehavior on visible  {
                fadeTarget: deck1waveform
            }
        }
        Skin.WaveformDisplay {
            id: deck2waveform
            group: "[Channel2]"
            height: root.stageActive ? 0 : root.waveformHeight
            infoChips: root.profileWaves && Theme.isStack
            overviewAbove: Theme.isStack
            overviewHeight: root.waveOverviewHeight
            visible: !root.maximizeLibrary && root.waveformHeight > 0 && !root.stageActive
            width: root.width

            FadeBehavior on visible  {
                fadeTarget: deck2waveform
            }
        }
        Skin.WaveformDisplay {
            id: deck4waveform
            group: "[Channel4]"
            height: root.stageActive ? 0 : root.waveformHeight
            infoChips: root.profileWaves && Theme.isStack && root.show4decks
            overviewAbove: Theme.isStack
            overviewHeight: root.waveOverviewHeight
            visible: root.show4decks && !root.maximizeLibrary && root.waveformHeight > 0 && !root.stageActive
            width: root.width

            FadeBehavior on visible  {
                fadeTarget: deck4waveform
            }
        }
        Skin.DeckRow {
            id: decks12
            leftDeckGroup: "[Channel1]"
            minimized: root.decksMinimized
            overviewOnWave: root.profileWaves
            rightDeckGroup: "[Channel2]"
            // Stack: the info of the decks is over the waveforms; Stage: the deck panels of
            // StageLayout (Play) or of the Browse page replace it
            visible: !root.deckRowsHidden && !root.stagePlay && !root.stageBrowse
            width: parent.width
        }
        Skin.CrossfaderRow {
            id: crossfader
            crossfaderWidth: decks12.mixer.width
            visible: !root.decksMinimized
            width: parent.width

            Skin.FadeBehavior on visible  {
                fadeTarget: crossfader
            }
        }
        Skin.DeckRow {
            id: decks34
            leftDeckGroup: "[Channel3]"
            minimized: root.decksMinimized || root.compact
            overviewOnWave: root.profileWaves
            rightDeckGroup: "[Channel4]"
            visible: root.show4decks && !root.deckRowsHidden
            width: parent.width

            Skin.FadeBehavior on visible  {
                fadeTarget: decks34
            }
        }
        Skin.SamplerRow {
            id: samplers
            visible: root.showSamplers && !root.stageActive
            width: parent.width

            Skin.FadeBehavior on visible  {
                fadeTarget: samplers
            }
        }
        Skin.EffectRow {
            id: effects
            visible: root.showEffects && !root.stageActive
            width: parent.width

            Skin.FadeBehavior on visible  {
                fadeTarget: effects
            }
        }
    }
    // [Master],maximize_library (a controller, e.g. SHIFT + LOAD 1 of the
    // FLX4) <-> the Library button. The control is saved in the settings but
    // the view always starts normal: at start the button wins. After that each
    // side follows the other; the control's echo is read back from the control
    // so a late echo cannot undo a newer change of the button.
    Mixxx.ControlProxy {
        id: maximizeLibraryControl

        property bool ready: false

        group: "[Master]"
        key: "maximize_library"

        Component.onCompleted: {
            maximizeLibraryControl.ready = true;
            if (maximizeLibraryControl.initialized)
                maximizeLibraryControl.value = maximizeLibraryButton.checked ? 1 : 0;
        }
        onValueChanged: (newValue) => {
            if (!maximizeLibraryControl.ready || !maximizeLibraryControl.initialized)
                return;
            // The control as it is now (a queued echo may be older)
            const on = maximizeLibraryControl.value > 0;
            if (maximizeLibraryButton.checked !== on)
                maximizeLibraryButton.checked = on;
        }
    }
    Connections {
        target: maximizeLibraryButton

        function onCheckedChanged() {
            if (maximizeLibraryControl.ready && maximizeLibraryControl.initialized)
                maximizeLibraryControl.value = maximizeLibraryButton.checked ? 1 : 0;
        }
    }
    // The library fills the space below the Column. It must not be a child
    // of the Column: its height would depend on the y the Column assigns,
    // and with the animated "move" transition that y got stuck off screen.
    Skin.Library {
        id: library

        anchors.bottom: parent.bottom
        // Stage Browse: the two deck panels are under the library
        anchors.bottomMargin: root.stageBrowse ? stageBrowseLoader.height : 0
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: content.bottom
        compact: root.compact
        visible: !root.dashboardMode && !root.screenAsleep && !(root.compact && (root.showMixer || root.waveformView))
        transform: Translate {
            x: root.orbitX
            y: root.orbitY
        }
    }
    // The Browse page of Stage: the deck panels of the Play page under the library. Only made
    // while that page is shown (like the deck row it replaces); the height is the one of the
    // panels, as in StageLayout.qml
    Loader {
        id: stageBrowseLoader

        active: root.stageBrowse
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        height: item ? item.implicitHeight : 0
        source: "StageBrowsePanels.qml"
        visible: !root.dashboardMode && !root.screenAsleep
        transform: Translate {
            x: root.orbitX
            y: root.orbitY
        }
    }
    // Cover while the phone turns (see beginOrientationChange)
    Rectangle {
        anchors.fill: parent
        color: "#0b0c0f"
        visible: root.orientationChanging
        z: 1000

        Image {
            anchors.centerIn: parent
            fillMode: Image.PreserveAspectFit
            height: Math.min(parent.width, parent.height) * 0.22
            mipmap: true
            source: "images/logo.png"
            width: height
        }
    }
    Skin.PortraitDashboard {
        id: dashboard

        anchors.fill: parent
        openedByUser: root.dashboardByUser
        visible: root.dashboardMode && !root.screenAsleep

        onContinueWithoutController: {
            root.dashboardDismissed = root.controllerCount === 0;
            root.dashboardByUser = false;
            root.enterDjView();
        }
        onShowTutorial: tutorial.open()
    }
    Skin.StemSlowBanner {
        id: stemSlowBanner

        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: parent.top
        anchors.topMargin: 8
        width: Math.min(parent.width - 16, 900)
        z: 100
    }
    Skin.UpdateBanner {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: parent.top
        // Under the stem banner when both are shown (they used to overlap)
        anchors.topMargin: stemSlowBanner.shown ? stemSlowBanner.height + 16 : 8
        width: Math.min(parent.width - 16, 900)
        z: 99
    }
    // Start screen: phases of the start, goes away by itself (a tap closes it)
    Skin.StartupSplash {
        id: startupSplash

        anchors.fill: parent
        // Where there is no controller grace period (desktop) it is always over
        controllerCount: root.controllerCount
        controllerSearchDone: !root.isAndroid || startupCheck.done
        z: 2000
    }
    // Tutorial: the interface is prepared per step and put back at the end
    property var tutorialSaved: null
    property string tutorialPendingView: ""
    // Phase 1 (now): the library flag. Phase 2 (200 ms later, after the
    // control proxy echoed it back): the buttons, so its echo cannot undo them.
    function tutorialView(view) {
        if (!tutorialSaved) {
            tutorialSaved = {
                library: showLibraryControl.value,
                mixer: showMixer,
                maximize: maximizeLibrary,
                effects: showEffects,
                samplers: showSamplers
            };
        }
        if (dashboardMode)
            return;
        tutorialPendingView = view;
        const b = tutorialSaved;
        if (view === "library" || view === "mixer")
            showLibraryControl.value = 1;
        else if (view === "waves" || view === "effects")
            showLibraryControl.value = compact ? 0 : 1;
        else
            showLibraryControl.value = b.library;
        tutorialApplyTimer.restart();
    }
    function tutorialApply2() {
        if (!tutorialSaved || dashboardMode)
            return;
        const b = tutorialSaved;
        const view = tutorialPendingView === "restore" ? "none" : tutorialPendingView;
        if (tutorialPendingView === "restore")
            tutorialSaved = null;
        maximizeLibrary = (view === "none") ? b.maximize : false;
        showMixer = (view === "mixer" && compact) ? true : ((view === "none") ? b.mixer : false);
        showEffects = (view === "effects") ? true : b.effects;
        showSamplers = b.samplers;
    }
    Timer {
        id: tutorialApplyTimer

        interval: 200
        onTriggered: root.tutorialApply2()
    }
    function tutorialRestore() {
        if (!tutorialSaved)
            return;
        if (dashboardMode) {
            tutorialSaved = null;
            return;
        }
        tutorialPendingView = "restore";
        showLibraryControl.value = tutorialSaved.library;
        tutorialApplyTimer.restart();
    }
    // Created when it is first opened
    Loader {
        id: tutorial

        readonly property bool opened: item ? item.opened : false

        function open() {
            active = true;
            item.open();
        }

        active: false
        anchors.fill: parent
        focus: opened
        z: 1000

        sourceComponent: Skin.Tutorial {
            onPrepareView: view => root.tutorialView(view)
            onRestoreView: {
                root.tutorialRestore();
                // Opened from the Dashboard: the back key goes to it again
                if (root.dashboardMode)
                    dashboard.forceActiveFocus();
            }
            targets: ({
                    toolbar: toolbar,
                    show4DecksButton: show4DecksButton,
                    maximizeLibraryButton: maximizeLibraryButton,
                    showMixerButton: showMixerButton,
                    waveformViewButton: waveformViewButton,
                    autoMixButton: autoMixButton,
                    liveStemsButton: liveStemsButton,
                    beatFxIndicator: beatFxIndicator,
                    perfModeButton: perfModeButton,
                    showDashboardButton: showDashboardButton,
                    helpButton: helpButton,
                    showPreferencesButton: showPreferencesButton,
                    deck1waveform: deck1waveform,
                    decks12: decks12,
                    crossfader: crossfader,
                    library: library
                })
        }
    }
    // First run: after the startup check, once, unless it was skipped/finished.
    // Only in the DJ view (the steps point at the decks and the toolbar): in
    // the Dashboard (no controller) it waits and starts when the DJ view opens
    Timer {
        interval: 3500
        running: !Mixxx.Config.tutorialDone && !root.dashboardMode
        repeat: false
        onTriggered: if (!Mixxx.Config.tutorialDone && !root.dashboardMode && !tutorial.opened) tutorial.open()
    }
    Skin.QuickSettingsPanel {
        id: quickPanel
        width: Math.min(parent.width - 16, 640)
        x: Math.round((parent.width - width) / 2)
        y: toolbar.height + 4

        onOpenDashboard: {
            root.dashboardByUser = true;
            root.enterDashboard();
        }
    }
    // Created when it is first opened
    Loader {
        id: autoMixPlaylistPopup

        function open() {
            active = true;
            item.open();
        }

        active: false
        anchors.fill: parent

        sourceComponent: Skin.AutoMixPlaylistPopup {
            parent: autoMixPlaylistPopup
            width: Math.min(autoMixPlaylistPopup.width - 16, 420)
            x: Math.round((autoMixPlaylistPopup.width - width) / 2)
            y: toolbar.height + 4
            height: Math.min(implicitHeight, autoMixPlaylistPopup.height - y - 8)
        }
    }
    function showNotice(text, warning) {
        notice.show(text, warning === true);
    }
    Skin.Notice {
        id: notice

        onClosed: {
            // Closed, or its time is over, without a button pressed
            if (root.stemEqDevice) {
                root.stemEqDevice.stopLearningStemEqButton();
                root.stemEqDevice = null;
            }
        }
        width: Math.min(parent.width - 16, 460)
        x: Math.round((parent.width - width) / 2)
        y: toolbar.height + 4
    }
    Mixxx.ControlProxy {
        group: "[Recording]"
        key: "problem"
        onValueChanged: (value) => {
            if (value === 1)
                root.showNotice(qsTr("Recording: less than 1 GB free on the phone."), true);
            else if (value === 2)
                root.showNotice(qsTr("Recording: the file could not be created. Check the free space and the Recordings folder."), true);
        }
    }
    // Android: a song sent by another app ("Share", "Open with")
    Connections {
        function onRequestAdded(title) {
            root.showNotice(qsTr("Added to the playlist Requests: %1").arg(title), false);
        }
        function onRequestFailed() {
            root.showNotice(qsTr("The shared file could not be added: not an audio file the app plays, or no room left."), true);
        }

        target: Mixxx.Library
    }
    Skin.AutoMixNotice {
        id: autoMixNotice
        width: Math.min(parent.width - 16, 460)
        x: Math.round((parent.width - width) / 2)
        y: toolbar.height + 4
    }
    // Created when it is first opened
    Loader {
        id: exportPopup

        function open() {
            active = true;
            item.open();
        }

        active: false
        anchors.fill: parent

        sourceComponent: Skin.ExportPopup {
            parent: exportPopup
            width: Math.min(exportPopup.width - 16, 520)
            x: Math.round((exportPopup.width - width) / 2)
            y: Math.round((exportPopup.height - height) / 2)
        }
    }
    // Created when it is first opened: its pages (audio routing above all) were
    // a large part of the startup, and on Android it is never opened
    Loader {
        id: settingsLoader

        active: false
        anchors.fill: parent

        sourceComponent: Skin.Settings {
            height: (root.compact || root.narrow) ? parent.height - 8 : Math.max(840, parent.height * 0.7)
            modal: true
            width: (root.compact || root.narrow) ? parent.width - 16 : Math.max(1400, parent.width * 0.8)
            x: Math.round((parent.width - width) / 2)
            y: Math.round((parent.height - height) / 2)

            Overlay.modal: Rectangle {
                id: overlayModal
                property real radius: 12

                // Android: no GaussianBlur behind modal popups (16-sample FBO pass over
                // the whole window); the plain 60% dim used without acceleration instead.
                readonly property bool hasHardwareAcceleration: !root.isAndroid && Mixxx.Config.useAcceleration()

                anchors.fill: parent
                color: Qt.alpha('#00000010', hasHardwareAcceleration ? 1.0 : 0.6)

                Repeater {
                    model: hasHardwareAcceleration ? 1 : 0
                    GaussianBlur {
                        anchors.fill: overlayModal
                        deviation: 4
                        radius: Math.max(0, overlayModal.radius)
                        samples: 16
                        source: content
                    }
                }
            }
        }
    }
}
