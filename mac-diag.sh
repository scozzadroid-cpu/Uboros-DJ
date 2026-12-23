#!/bin/bash
# Why main.qml does not load: the same package with small changes, one start each
mkdir -p out ~/Music; L=out/diag.txt
D=$(ls dmg/*.dmg | head -1); yes | PAGER=cat hdiutil attach "$D" -nobrowse -mountpoint /tmp/ub > /dev/null 2>&1
SRC=$(ls -d /tmp/ub/*.app); ENT=/tmp/ent.plist
codesign -d --entitlements - --xml "$SRC" > $ENT 2>/dev/null; /usr/libexec/PlistBuddy -c 'Set :com.apple.security.app-sandbox false' $ENT
run() { # name, extra env
  local n=$1; shift; local A=/tmp/v/$n/UborosDJ.app
  codesign --force --deep -s - --entitlements $ENT "$A" > /dev/null 2>&1
  rm -rf /tmp/set-$n; mkdir -p /tmp/set-$n; printf '[Config]\nVersion 2.7.0\n' > /tmp/set-$n/mixxx.cfg
  python3 - /tmp/set-$n <<'P'
import sys
P
  env "$@" "$A/Contents/MacOS/UborosDJ" --settings-path /tmp/set-$n > out/$n.txt 2>&1 & local p=$!
  sleep 9; [ -x ./click ] && ./click key 36; sleep 5; ./click 900 378 1; sleep 9; screencapture -x out/$n.png
  echo "== $n: $(grep -c 'Failed to load QML' out/$n.txt) failed; alive $(kill -0 $p 2>/dev/null && echo yes || echo no)" | tee -a $L
  grep -E 'non-existent|unavailable|is not a type|Failed to load' out/$n.txt | cut -c1-220 | head -6 | tee -a $L
  kill -9 $p 2>/dev/null; sleep 1
}
new() { mkdir -p /tmp/v/$1; cp -R "$SRC" /tmp/v/$1/; echo "/tmp/v/$1/UborosDJ.app/Contents/Resources/qml"; }
sed -n '/^cat > click.swift/,/^S$/p' mac-try.sh > /tmp/mk.sh; bash /tmp/mk.sh; swiftc -O click.swift -o click
new trace > /dev/null; run trace QML_IMPORT_TRACE=1 QT_LOGGING_RULES="qt.qml.import*=true;qt.qml.typeresolution*=true"
new nocache > /dev/null; run nocache QML_DISABLE_DISK_CACHE=1
Q=$(new noskin); sed -i '' -e 's/^Skin\.Button {/Button {/' -e '/^import "\." as Skin/d' "$Q/ControlButton.qml"; run noskin A=1
Q=$(new renamed); sed -i '' 's/"highlight"/"highlight"/' "$Q/Button.qml"; mv "$Q/Button.qml" "$Q/UbButton.qml"; grep -rl 'Skin\.Button {' "$Q" | while read -r f; do sed -i '' 's/Skin\.Button {/Skin.UbButton {/' "$f"; done; grep -rlE '(^|[^.A-Za-z])Button \{' "$Q" | head -20 | tee -a $L; run renamed A=1
true
