#!/bin/sh
# Ubuntu 24.04 has Qt 6.4: take out of res/qml the properties that came later. One unknown property is enough to stop the
# whole interface, and QML has no conditional assignment. Without them the digits of the clocks are a little less even and
# some curves are drawn with triangles. Run it on a copy or in CI, before the configure step; never commit the result.
#   font.features            Qt 6.6
#   Shape.CurveRenderer      Qt 6.6
#   paddings of the window   Qt 6.9 (safe area of a phone: nothing to do on a computer)
#   Overlay, SplitHandle     before Qt 6.5 only in QtQuick.Controls, not in QtQuick.Controls.Basic
set -e
cd "$(dirname "$0")/../res/qml"
grep -rlE '^ *(font\.features:|preferredRendererType: *Shape\.CurveRenderer)' --include=*.qml . | while read -r f; do
    sed -i -E '/^ *font\.features:/d; /^ *preferredRendererType: *Shape\.CurveRenderer/d' "$f"
    echo "older Qt: $f"
done
grep -rlE '\b(Overlay|SplitHandle)\.' --include=*.qml . | while read -r f; do
    sed -i -E 's/\b(Overlay|SplitHandle)\./OldControls.\1./g; 0,/^import QtQuick.Controls.Basic.*/s//&\nimport QtQuick.Controls as OldControls/' "$f"
    echo "older Qt: $f"
done
# only in the window itself: four spaces
sed -i -E '/^    (top|bottom|left|right)Padding:/d' main.qml
