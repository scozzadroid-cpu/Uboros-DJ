#!/bin/bash
# What a person sees at the first opening of the downloaded app. Pictures only.
mkdir -p out ~/Music; D=$(ls dmg/*.dmg | head -1)
sed -n '/^cat > click.swift/,/^S$/p' mac-try.sh > /tmp/mk.sh; bash /tmp/mk.sh; swiftc -O click.swift -o click
cat > scroll.swift <<'S'
import CoreGraphics
import Foundation
let a = CommandLine.arguments; let p = CGPoint(x: Double(a[1])!, y: Double(a[2])!)
CGEvent(mouseEventSource: nil, mouseType: .mouseMoved, mouseCursorPosition: p, mouseButton: .left)?.post(tap: .cghidEventTap); usleep(200000)
for _ in 0..<40 { CGEvent(scrollWheelEvent2Source: nil, units: .pixel, wheelCount: 1, wheel1: -120, wheel2: 0, wheel3: 0)?.post(tap: .cghidEventTap); usleep(20000) }
S
swiftc -O scroll.swift -o scroll
shot() { screencapture -x "out/$1.png"; }
xattr -w com.apple.quarantine "0083;00000000;Safari;" "$D"; open "$D"; sleep 12; shot 1-disk
V=$(ls -d /Volumes/*boros* | head -1); echo "volume $V"; cp -R "$V/UborosDJ.app" /Applications/; xattr -w com.apple.quarantine "0083;00000000;Safari;" /Applications/UborosDJ.app; hdiutil detach "$V" -quiet
(open /Applications/UborosDJ.app > /dev/null 2>&1 &); sleep 25; shot 2-warning; if [ "$(uname -m)" = arm64 ]; then ./click 452 339 1; else ./click 900 411 1; fi; sleep 3; shot 3-closed
open "x-apple.systempreferences:com.apple.settings.PrivacySecurity.extension?Security"; sleep 10; shot 4-settings
osascript -e 'tell application "System Settings" to activate' >/dev/null 2>&1 & sleep 3
W=$(system_profiler SPDisplaysDataType 2>/dev/null | grep -m1 -o 'Resolution: [0-9]*' | grep -o '[0-9]*'); X=$(( ${W:-1024} / 2 + 100 )); ./scroll $X 450; sleep 2; shot 5-settings-bottom
sw_vers; true
