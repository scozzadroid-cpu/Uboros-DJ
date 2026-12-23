#!/bin/bash
# Which interface files load on macOS: main.qml replaced by a small one that loads them and prints the errors
mkdir -p out ~/Music; L=out/diag.txt
D=$(ls dmg/*.dmg | head -1); yes | PAGER=cat hdiutil attach "$D" -nobrowse -mountpoint /tmp/ub > /dev/null 2>&1
SRC=$(ls -d /tmp/ub/*.app); ENT=/tmp/ent.plist
codesign -d --entitlements - --xml "$SRC" > $ENT 2>/dev/null; /usr/libexec/PlistBuddy -c 'Set :com.apple.security.app-sandbox false' $ENT
sed -n '/^cat > click.swift/,/^S$/p' mac-try.sh > /tmp/mk.sh; bash /tmp/mk.sh; swiftc -O click.swift -o click
new() { mkdir -p /tmp/v/$1; cp -R "$SRC" /tmp/v/$1/; echo "/tmp/v/$1/UborosDJ.app/Contents/Resources/qml"; }
SET=/tmp/set; FIRST=1
run() { local n=$1; shift; local A=/tmp/v/$n/UborosDJ.app
  codesign --force --deep -s - --entitlements $ENT "$A" > /dev/null 2>&1; mkdir -p $SET
  "$A/Contents/MacOS/UborosDJ" --settings-path $SET --log-level debug "$@" > out/$n.txt 2>&1 & local p=$!
  if [ $FIRST = 1 ]; then sleep 14; ./click key 36; sleep 6; ./click 900 378 1; FIRST=0; fi
  sleep 14; screencapture -x out/$n.png
  echo "== $n: alive $(kill -0 $p 2>/dev/null && echo yes || echo no)" | tee -a $L
  grep -E 'UBT|non-existent|unavailable|is not a type|Failed to load' out/$n.txt | cut -c1-330 | tee -a $L
  kill -9 $p 2>/dev/null; sleep 1; }
tester() { # folder, files in order
  local q=$1; shift; local l=""; for f in "$@"; do l="$l\"$f\","; done
  cat > "$q/main.qml" <<Q
import QtQuick
import QtQuick.Window
Window { visible: true; width: 300; height: 200; title: "test"
  Component.onCompleted: { var l = [$l]; for (var i = 0; i < l.length; i++) { var c = Qt.createComponent(l[i]); console.warn("UBT", l[i], c.status === Component.Ready ? "ok" : c.errorString().replace(/file:\/\/[^ ]*\/qml\//g, "").replace(/\n/g, " | ")); } console.warn("UBT end"); } }
Q
}
Q=$(new control); tester "$Q" ControlButton.qml Button.qml WaveformOverview.qml WaveformDisplay.qml Deck.qml; run control
Q=$(new button); tester "$Q" Button.qml ControlButton.qml Deck.qml; run button
# one property at a time on Button
Q=$(new uses); for p in 'activeColor: "red"' 'highlight: true' 'normalColor: "red"' 'flat: true' 'visualHeight: 3' 'checkable: true' 'flatFontPixelSize: 3'; do n=T$(echo "$p" | tr -cd 'a-zA-Z' ); printf 'import "." as Skin\nSkin.Button { %s }\n' "$p" > "$Q/$n.qml"; done; tester "$Q" $(cd "$Q"; ls T*.qml | grep -v -E '^T(utorial|rack|ext|oggle|ool)'); run uses
# a copy of Button without the extra imports
Q=$(new noeffects); sed -i '' '/^import Qt5Compat/d' "$Q/Button.qml"; tester "$Q" ControlButton.qml; run noeffects
Q=$(new small); printf 'import QtQuick\nItem { property bool highlight: false; property color activeColor: "red"; signal pressed(); signal released() }\n' > "$Q/Button.qml"; tester "$Q" ControlButton.qml; run small
Q=$(new small2); printf 'import QtQuick\nimport QtQuick.Controls.Basic\nAbstractButton { property bool highlight: false; property color activeColor: "red" }\n' > "$Q/Button.qml"; tester "$Q" ControlButton.qml; run small2
Q=$(new all); tester "$Q" $(cd "$Q"; ls *.qml | grep -v '^main.qml'); run all
true
