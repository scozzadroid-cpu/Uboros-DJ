#!/bin/bash
# Opens the new macOS package on a clean Mac and takes pictures of the screen. Nothing is published.
mkdir -p out ~/Music; L=out/result.txt; say() { echo "$*" | tee -a $L; }
shot() { screencapture -x "out/$1.png" || say "no shot $1"; }
D=$(ls dmg/*.dmg | head -1); say "dmg $D $(stat -f %z "$D")"
yes | PAGER=cat hdiutil attach "$D" -nobrowse -mountpoint /tmp/ub 2>&1 | tail -4 | tee -a $L; [ -d /tmp/ub/*.app ] || { say "NOT MOUNTED"; exit 1; }; ls -la /tmp/ub | tee -a $L
A=$(ls -d /tmp/ub/*.app); cp -R "$A" /Applications/; APP=/Applications/$(basename "$A"); hdiutil detach /tmp/ub -quiet
say "app $APP"; plutil -p "$APP/Contents/Info.plist" | tee -a $L
codesign -dv --entitlements - "$APP" 2>&1 | head -40 | tee -a $L; codesign --verify --deep --strict "$APP" 2>&1 | tee -a $L; say "verify $?"
spctl -a -vv "$APP" 2>&1 | tee -a $L
B="$APP/Contents/MacOS/$(plutil -extract CFBundleExecutable raw "$APP/Contents/Info.plist")"; file "$B" | tee -a $L
otool -L "$B" | grep -v -E '/System/|/usr/lib/' | tee -a $L
# a Mixxx of the user: must stay as it is
OLD="$HOME/Library/Application Support/Mixxx"; mkdir -p "$OLD"; echo "[Config]" > "$OLD/mixxx.cfg"; echo keep > "$OLD/mixxxdb.sqlite"
python3 - "$HOME/Music" <<'P'
import math, struct, sys, wave
for name, f, bpm in (("Afterglow", 110, 124), ("Deep Signal", 146.8, 126)):
    w = wave.open(sys.argv[1] + "/" + name + ".wav", "wb"); w.setnchannels(2); w.setsampwidth(2); w.setframerate(44100); beat = 44100 * 60 / bpm; o = bytearray()
    for i in range(44100 * 60):
        p = (i % beat) / 44100; k = math.exp(-p * 18) * math.sin(2 * math.pi * 55 * p * (1 + math.exp(-p * 40))) * .6; s = .18 * math.sin(2 * math.pi * f * i / 44100) * (1 - math.exp(-p * 9)); v = int((k + s) * 30000); o += struct.pack("<hh", v, v)
    w.writeframes(bytes(o)); w.close()
P
cat > click.swift <<'S'
import CoreGraphics
import Foundation
let a = CommandLine.arguments
if a[1] == "key" {
    let f: CGEventFlags = a.count > 3 ? .maskCommand : []
    for d in [true, false] { let e = CGEvent(keyboardEventSource: nil, virtualKey: CGKeyCode(Int(a[2])!), keyDown: d); e?.flags = f; e?.post(tap: .cghidEventTap); usleep(60000) }
} else {
    let p = CGPoint(x: Double(a[1])!, y: Double(a[2])!)
    CGEvent(mouseEventSource: nil, mouseType: .mouseMoved, mouseCursorPosition: p, mouseButton: .left)?.post(tap: .cghidEventTap); usleep(200000)
    for n in 1...(Int(a[3]) ?? 1) { for t in [CGEventType.leftMouseDown, .leftMouseUp] { let e = CGEvent(mouseEventSource: nil, mouseType: t, mouseCursorPosition: p, mouseButton: .left); e?.setIntegerValueField(.mouseEventClickState, value: Int64(n)); e?.post(tap: .cghidEventTap); usleep(60000) } }
}
S
swiftc -O click.swift -o click 2>&1 | tail -3 | tee -a $L
N=$(basename "$B"); alive() { pgrep -x "$N" >/dev/null && echo yes || echo NO; }
shot 0-desktop
open "$APP"; for t in 1 2 3 4 5; do sleep 8; shot "1-open-$t"; say "open $t alive $(alive)"; done
if grep -q 'took more than 2000 ms to initialize' "$B" || [ -n "$(strings "$B" | grep -m1 AudioUnitBackend)" ]; then say "with Audio Units"; ./click 960 423 1; sleep 5; shot 2-au; fi
./click key 36; sleep 8; shot 2-enter; ./click 900 378 1; sleep 10; shot 2-mic; sleep 30; shot 2-later; say "enter alive $(alive)"
n=3; while read -r x y c w; do [ -z "$x" ] && continue; ./click "$x" "$y" "$c"; sleep "$w"; shot "$n-click-$x-$y"; n=$((n+1)); done < $([ "$(uname -m)" = arm64 ] && echo clicks-mac-arm64.txt || echo clicks-mac.txt)
say "after clicks alive $(alive)"
./click key 12 cmd; sleep 8; say "closed, alive $(alive), crash reports: $(ls ~/Library/Logs/DiagnosticReports 2>/dev/null | grep -c -i uboros)"; pkill -9 -x "$N"
for r in 1 2 3 4 5 6 7 8; do open "$APP"; sleep 12; say "start $r alive $(alive)"; pkill -9 -x "$N"; sleep 2; done
say "Mixxx folder:"; ls -la "$OLD" | tee -a $L; cat "$OLD/mixxxdb.sqlite" | tee -a $L
find "$HOME/Library/Containers" -maxdepth 1 -iname '*uboros*' -o -maxdepth 1 -iname '*mixxx*' 2>/dev/null | tee -a $L
find "$HOME/Library/Containers" "$HOME/Library/Application Support" -maxdepth 6 -name 'mixxx*' 2>/dev/null | grep -v -i chrome | tee -a $L
find "$HOME/Library/Containers" "$HOME/Library/Application Support" -name 'mixxx.log*' 2>/dev/null | while read -r f; do cp "$f" "out/$(basename "$f").txt"; done
cp ~/Library/Logs/DiagnosticReports/*boros* out/ 2>/dev/null
cp -R "$APP" /tmp/Quar.app; xattr -w com.apple.quarantine "0083;00000000;Safari;" /tmp/Quar.app; (open /tmp/Quar.app > /dev/null 2>&1 &); sleep 12; shot 9-quarantine
true
