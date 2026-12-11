import QtQuick 2.12
import "Theme"

// A Text in the typeface of the interface profile (Theme.fontFamily): the Stage
// files use it instead of Text, which would take the font of the application.
Text {
    font.family: Theme.fontFamily
}
