import QtQuick 2.12
import "Profiles.js" as Profiles
pragma Singleton

QtObject {
    // Interface profile ("uboros", "club" or "stack"): set by main.qml from
    // Mixxx.Config.interfaceProfile. The palette and the waveform colors
    // below follow it; "uboros" keeps the original values (see Profiles.js)
    property string profile: "uboros"
    readonly property var pal: Profiles.palette(profile)
    // Layout of the profile (blocks of main.qml, DeckRow, WaveformDisplay,
    // Library, TrackList...). "uboros" is the original layout: every layout
    // value below has the original number as its default branch
    readonly property bool isClub: profile === "club"
    readonly property bool isStack: profile === "stack"
    // "stage": its own layout (StageLayout.qml, chosen in main.qml): big stacked
    // waveforms with a column per deck and one for the effects, the decks as
    // panels at the bottom, Play and Browse pages
    readonly property bool isStage: profile === "stage"
    // Overview of each deck on its waveform (compact DJ view): Club full width
    // under the waveform, Stack thin above it; 0 = it stays in the deck
    readonly property int waveOverviewHeight: isClub ? 15 : (isStack ? 10 : 0)
    // Height of the waveforms: Stack x1.25 up to 150 dp (uboros: x1, up to 120)
    readonly property real waveHeightScale: isStack ? 1.25 : 1.0
    readonly property int waveHeightMax: isStack ? 150 : 120
    // Share of the width for the sources of the library (0 = the original
    // width: 170 dp max on a phone, 415 dp otherwise)
    readonly property real librarySidebarShare: (isClub || isStage) ? 0.22 : (isStack ? 0.18 : 0.0)
    // Rows and text of the track list
    readonly property int trackRowHeight: isStack ? 18 : (isClub ? 22 : (Qt.platform.os === "android" ? 22 : 30))
    readonly property int trackFontSize: isStack ? 11 : (Qt.platform.os === "android" ? 12 : 14)
    // OLED burn-in protection (Mixxx.Config.burnInProtection, set by main.qml):
    // the whites that stay on the screen for hours are a bit dimmer
    property bool dimWhites: false
    property color playMarkerColor: isStage ? (dimWhites ? "#9a9a9a" : "#fcfcf6") : (dimWhites ? "#8c8c8c" : "#D9D9D9")
    property color accent: pal.accent
    property color accentColor: pal.accentColor
    property color backgroundColor: pal.backgroundColor
    property color blue: "#01dcfc"
    property color bpmSliderBarColor: green
    property color buttonNormalColor: midGray
    property color crossfaderBarColor: red
    property color crossfaderOrientationColor: lightGray
    property color darkGray: pal.darkGray
    property color darkGray2: pal.darkGray2
    property color darkGray3: pal.darkGray3
    property color deckActiveColor: green
    property color deckBackgroundColor: darkGray
    property color deckLineColor: pal.deckLineColor
    property color deckTextColor: white
    property color effectColor: yellow
    property color effectUnitColor: red
    property color embeddedBackgroundColor: "#a0000000"
    property color eqFxColor: red
    property color eqHighColor: white
    property color eqLowColor: white
    property color eqMidColor: white
    // The star (favourite) of a track
    property color favouriteColor: "#ffd24a"
    // The skull of a track: dangerous to play in an evening (good, but not for dancing)
    property color skullColor: "#ff6b6b"
    property color gainKnobColor: blue
    property color green: "#85c85b"
    // Frame behind the knobs: the surface of the profile (was a neutral #262626)
    property color knobBackgroundColor: darkGray2
    property color lightGray2: "#b0b0b0"
    property color lightGray: "#747474"
    property color midGray: pal.midGray
    property color panelSplitterBackground: backgroundColor
    property color panelSplitterHandleActive: lightGray2
    property color panelSplitterHandle: midGray
    property color pflActiveButtonColor: blue
    property color red: "#ea2a4e"
    property color samplerColor: blue
    property color sunkenBackgroundColor: pal.sunkenBackgroundColor
    property color textColor: white
    property color toolbarActiveColor: white
    property color toolbarBackgroundColor: pal.toolbarBackgroundColor
    property color volumeSliderBarColor: blue
    property color warningColor: "#7D3B3B"
    // Shared look of the cards (banners, panels, empty states): one set of radii,
    // surfaces and state colors so that the messages of the app look alike
    readonly property int radiusSmall: 4
    readonly property int radiusMedium: 8
    readonly property int radiusLarge: 12
    readonly property color cardColor: "#161a20"
    readonly property color cardBorderColor: "#2a303a"
    readonly property color errorColor: "#ff5d73"
    readonly property color successColor: green
    readonly property color infoColor: accentColor
    // Corner of the small buttons (toolbar, hotcues, CUE/PLAY...)
    readonly property int radiusButton: 6
    // One spacing scale for margins and gaps (dp)
    readonly property int spacingXS: 2
    readonly property int spacingS: 4
    readonly property int spacingM: 8
    readonly property int spacingL: 12
    readonly property int spacingXL: 16
    // One type scale (pixel sizes): captions and chips, secondary text, body,
    // titles of cards, page titles
    readonly property int fontSizeCaption: 10
    readonly property int fontSizeSmall: 12
    readonly property int fontSizeBody: 14
    readonly property int fontSizeTitle: 16
    readonly property int fontSizeHeadline: 20
    // Three weights (Open Sans Regular, Semibold and Bold are bundled): bold
    // only for the first thing to read in a block (track title, BPM, time,
    // page titles), semibold for labels, buttons and chips, regular for the
    // rest. When everything is bold nothing stands out
    readonly property int weightStrong: Font.Bold
    readonly property int weightLabel: Font.DemiBold
    readonly property int weightBody: Font.Normal
    // Letter spacing of the labels in capitals (toolbar, column headers)
    readonly property real capsLetterSpacing: 0.8
    // Second level of text, between white and the muted gray: artists and
    // lines that must stay readable from a distance
    property color textSecondaryColor: isStage ? (dimWhites ? "#a0a0a0" : "#b8b8b8") : (dimWhites ? "#a3a9b1" : "#b4bac3")
    // Numbers that change while playing (BPM, time, tempo): every digit as
    // wide as the others, so the text does not jitter (OpenType "tnum")
    readonly property var numericFeatures: ({
            "tnum": 1
        })
    // Smallest touch target: 44 dp for a finger on Android, less with a mouse
    readonly property int touchTarget: Qt.platform.os === "android" ? 44 : 32
    // States of the flat controls: a lighter surface while pressed, faded when disabled
    readonly property real disabledOpacity: 0.4
    readonly property color surfacePressedColor: Qt.lighter(pal.buttonBackgroundColor, 1.6)
    // Hairlines between rows and columns of lists
    readonly property color dividerColor: Qt.rgba(1, 1, 1, 0.06)
    // Flat knobs (Knob.qml): face, its edge and the track of the value arc
    readonly property color knobFaceColor: Qt.lighter(pal.buttonBackgroundColor, 1.45)
    readonly property color knobEdgeColor: Qt.lighter(pal.buttonBorderColor, 1.5)
    readonly property color knobTrackColor: Qt.rgba(1, 1, 1, 0.14)
    property color waveformBeatColor: lightGray
    property color waveformCursorColor: white
    property color waveformMarkerDefault: '#ff7a01'
    property color waveformMarkerIntroOutroColor: '#2c5c9a'
    property color waveformMarkerLabel: Qt.rgba(255, 255, 255, 0.8)
    property color waveformMarkerLoopColor: '#00b400'
    property color waveformMarkerLoopColorDisabled: '#FFFFFF'
    property color waveformPostrollColor: midGray
    property color waveformPrerollColor: midGray
    property color white: isStage ? (dimWhites ? "#c8c8c8" : "#f6f6f6") : (dimWhites ? "#c4c7cb" : "#e4e7eb")
    property color yellow: "#fca001"
    // Deck colors (uboros: 1 blue, 2 orange, 3 green, 4 magenta), by profile
    readonly property var deckColors: pal.deck
    function deckColor(group) {
        const match = /(\d+)\]$/.exec(group || "");
        const index = match ? parseInt(match[1]) - 1 : 0;
        return deckColors[(index % deckColors.length + deckColors.length) % deckColors.length];
    }
    // Camelot wheel colors (1..12), as on the usual key wheels
    function camelotColor(n) {
        return Qt.hsla(((n - 1) * 30 + 90) % 360 / 360, 0.75, 0.55, 1);
    }
    property color textMutedColor: pal.textMutedColor
    property color buttonBorderColor: pal.buttonBorderColor
    property color buttonBackgroundColor: pal.buttonBackgroundColor
    // Scrolling waveforms and overviews (WaveformDisplay.qml, WaveformOverview.qml),
    // by profile
    property color waveLow: pal.waveLow
    property color waveMid: pal.waveMid
    property color waveHigh: pal.waveHigh
    property color waveAxes: pal.waveAxes
    property real waveGain: pal.waveGain
    property color waveBeat: pal.waveBeat
    property color waveBackground: pal.waveBackground
    property color wavePreroll: pal.wavePreroll
    property color waveEndOfTrack: pal.waveEndOfTrack
    // Added to the default zoom of the waveform
    property int waveZoomOffset: pal.waveZoomOffset
    // Where the play marker sits on the waveform (0.5 = in the middle; Stage 24 %: more of what
    // is coming), the height of the beat ticks at the top and the bottom of the waveform
    // (0 = lines over the whole height) and the color of a loop on it
    readonly property real wavePlayMarkerPosition: isStage ? 0.24 : 0.5
    readonly property real waveBeatTickHeight: isStage ? 9 : 0
    readonly property real waveGainMid: isStage ? 0.75 : 1.0
    readonly property real waveGainHigh: isStage ? 0.5 : 1.0
    // The power each band is raised to before its gain (Mixxx.WaveformRendererFiltered, 1 = linear).
    // Stage: below 1 lifts the quiet mids and highs, so the three bands show as blue lows outside,
    // an amber body and a cream core
    readonly property real waveCurveLow: isStage ? 0.85 : 1.0
    readonly property real waveCurveMid: isStage ? 0.4 : 1.0
    readonly property real waveCurveHigh: isStage ? 0.33 : 1.0
    readonly property color waveLoopColor: isStage ? "#ff6414" : "#00b400"
    // How much of the loop color covers the waveform (Stage: a brown fill, the bands stay readable)
    readonly property real waveLoopOpacity: isStage ? 0.42 : 0.7
    // Stage: black, neutral grays, flat surfaces, square corners, one blue for what is
    // selected, orange for the leader and the loop, red for the tempo range
    // Stage: the deck panels show the time played instead of the time left while this is on (a tap
    // on the time, both decks); a view choice that lasts until the app is closed, not a setting
    property bool stageTimeElapsed: false
    readonly property color stageBlack: "#000000"
    // Rows and columns, the top bar and the rail, tabs and headers, light rows
    readonly property color stageRow: "#1c1c1c"
    readonly property color stageBar: "#242424"
    readonly property color stageTab: "#343434"
    readonly property color stageTab2: "#2c2c2c"
    // A selected gray tab (the light gray of STATUS)
    readonly property color stageTabOn: "#7a7a7a"
    readonly property color stageBlue: "#047ce4"
    readonly property color stageOrange: "#f4741c"
    readonly property color stageRed: "#f4441c"
    readonly property color stageBrown: "#682808"
    // The line under the tab of a deck and over its panel
    readonly property color stageTeal: "#17586a"
    readonly property color stageSteel: "#6b8a8e"
    readonly property color stageWhite: "#fcfcfc"
    // Labels (TRACK, TEMPO, REMAIN...) and the dimmed text
    readonly property color stageLabel: "#b4b4b4"
    readonly property color stageDim: "#747474"
    // The eight hot cue colors of the player (A to H)
    readonly property var stageHotCues: ["#ed0583", "#3e05d5", "#0201cd", "#21d3dd", "#12e949", "#80d218", "#e6ee0c", "#e60403"]
    // Names, descriptions and cycle of the profiles (Settings > Interface, dashboard)
    readonly property var profileIds: Profiles.ids
    function paletteOf(id) {
        return Profiles.palette(id);
    }
    function profileName(id) {
        return Profiles.name(id);
    }
    function profileDescription(id, italian) {
        return Profiles.description(id, italian);
    }
    function nextProfile(id) {
        return Profiles.next(id);
    }
    property int buttonFontPixelSize: 10
    property int textFontPixelSize: 14
    // Stage: Source Sans 3 (res/fonts, SIL OFL), a humanist sans with thin figures; the others
    // keep Open Sans, the font of the application
    property string fontFamily: isStage ? "Source Sans 3" : "Open Sans"
    property string imgBpmSliderBackground: "images/slider_bpm.svg"
    property string imgButton: "images/button.svg"
    property string imgButtonPressed: "images/button_pressed.svg"
    property string imgCrossfaderBackground: "images/slider_crossfader.svg"
    property string imgCrossfaderHandle: "images/slider_handle_crossfader.svg"
    property string imgKnob: "images/knob.svg"
    property string imgKnobMini: "images/miniknob.svg"
    property string imgKnobMiniShadow: "images/miniknob_shadow.svg"
    property string imgKnobShadow: "images/knob_shadow.svg"
    property string imgMicDuckingSlider: "images/slider_micducking.svg"
    property string imgMicDuckingSliderHandle: "images/slider_handle_micducking.svg"
    property string imgPopupBackground: imgButton
    property string imgSectionBackground: "images/section.svg"
    property string imgSliderHandle: "images/slider_handle.svg"
    property string imgVolumeSliderBackground: "images/slider_volume.svg"
}
