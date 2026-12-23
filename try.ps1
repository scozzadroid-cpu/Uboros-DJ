New-Item -ItemType Directory -Force out | Out-Null
Add-Type -AssemblyName System.Windows.Forms, System.Drawing
function Shot($n) { $b = [System.Windows.Forms.SystemInformation]::VirtualScreen; $m = New-Object System.Drawing.Bitmap $b.Width, $b.Height; $g = [System.Drawing.Graphics]::FromImage($m); $g.CopyFromScreen($b.Left, $b.Top, 0, 0, $m.Size); $m.Save("$PWD\out\$n.png"); "shot $n $($b.Width)x$($b.Height)" }
function Apps { Get-ItemProperty 'HKLM:\Software\Microsoft\Windows\CurrentVersion\Uninstall\*' | Where-Object { $_.DisplayName -match 'mixxx|ub.ros' } | ForEach-Object { "  $($_.DisplayName) $($_.DisplayVersion) - $($_.Publisher)" } }
$log = { param($m) $m | Tee-Object -Append out\result.txt }
$p = Start-Process msiexec -ArgumentList '/i', "$PWD\mixxx.msi", '/qn', '/l*v', "$PWD\out\mixxx.log" -Wait -PassThru; & $log "official Mixxx: exit $($p.ExitCode)"; & $log (Apps)
$msi = (Get-ChildItem msi\*.msi)[0].FullName
$p = Start-Process msiexec -ArgumentList '/i', "`"$msi`"", '/qn', '/l*v', "$PWD\out\uboros.log" -Wait -PassThru; & $log "ours: exit $($p.ExitCode)"; & $log 'installed now:'; & $log (Apps)
Get-ChildItem 'C:\Program Files' -Directory | Where-Object Name -match 'mixxx|ub.ros' | ForEach-Object { & $log "  folder $($_.FullName)" }
Get-ChildItem 'C:\ProgramData\Microsoft\Windows\Start Menu\Programs', 'C:\Users\Public\Desktop', "$env:USERPROFILE\Desktop" -Recurse -Filter *.lnk | Where-Object Name -match 'mixxx|ub.ros' | ForEach-Object { & $log "  link $($_.FullName)" }
$exe = Get-ChildItem 'C:\Program Files' -Recurse -Filter mixxx.exe | Where-Object FullName -match 'ub.ros' | Select-Object -First 1
& $log "exe $($exe.FullName)"
# two test tracks
$mus = "$env:USERPROFILE\Music"; New-Item -ItemType Directory -Force $mus | Out-Null
Set-Content tone.py @'
import math, struct, sys, wave
for name, f, bpm in (("Afterglow", 110, 124), ("Deep Signal", 146.8, 126)):
    w = wave.open(sys.argv[1] + "/" + name + ".wav", "wb"); w.setnchannels(2); w.setsampwidth(2); w.setframerate(44100); beat = 44100 * 60 / bpm; o = bytearray()
    for i in range(44100 * 60):
        p = (i % beat) / 44100; k = math.exp(-p * 18) * math.sin(2 * math.pi * 55 * p * (1 + math.exp(-p * 40))) * .6; s = .18 * math.sin(2 * math.pi * f * i / 44100) * (1 - math.exp(-p * 9)); v = int((k + s) * 30000); o += struct.pack("<hh", v, v)
    w.writeframes(bytes(o)); w.close()
'@
python tone.py $mus; Get-ChildItem $mus | ForEach-Object { & $log "  $($_.Name) $($_.Length)" }
function Run($tag, $secs) {
  (New-Object -ComObject Shell.Application).MinimizeAll(); Start-Sleep 2
  $q = Start-Process $exe.FullName -PassThru -WorkingDirectory $exe.DirectoryName
  Start-Sleep 25; Shot "$tag-1"; [System.Windows.Forms.SendKeys]::SendWait('{ENTER}'); Start-Sleep 6; Shot "$tag-2"; [System.Windows.Forms.SendKeys]::SendWait('{ENTER}'); Start-Sleep $secs; Shot "$tag-3"; Start-Sleep 25; Shot "$tag-4"
  & $log "$tag alive: $(-not $q.HasExited) $(if ($q.HasExited) { $q.ExitCode }) window: '$((Get-Process -Id $q.Id -ErrorAction SilentlyContinue).MainWindowTitle)'"
  Stop-Process -Id $q.Id -Force -ErrorAction SilentlyContinue; Start-Sleep 3
}
Add-Type 'using System; using System.Runtime.InteropServices; public class U { [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y); [DllImport("user32.dll")] public static extern void mouse_event(uint f, uint x, uint y, uint d, UIntPtr e); [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr h, int c); [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h); }'
function Click($x, $y, $n = 1) { [U]::SetCursorPos($x, $y) | Out-Null; Start-Sleep -Milliseconds 300; for ($i = 0; $i -lt $n; $i++) { [U]::mouse_event(2, 0, 0, 0, [UIntPtr]::Zero); [U]::mouse_event(4, 0, 0, 0, [UIntPtr]::Zero); Start-Sleep -Milliseconds 110 } }
Copy-Item mesa\x64\*.dll $exe.DirectoryName
for ($r = 1; $r -le 2; $r++) {
  (New-Object -ComObject Shell.Application).MinimizeAll(); Start-Sleep 2
  $q = Start-Process $exe.FullName -PassThru -WorkingDirectory $exe.DirectoryName; Start-Sleep 22
  if ($r -eq 1) { [System.Windows.Forms.SendKeys]::SendWait('{ENTER}'); Start-Sleep 25 }
  $h = (Get-Process -Id $q.Id).MainWindowHandle; [U]::ShowWindow($h, 3) | Out-Null; [U]::SetForegroundWindow($h) | Out-Null; Start-Sleep 5; Shot "use$r-1"
  $c = Get-Content clicks.txt | Where-Object { $_ }; $k = 2
  foreach ($l in $c) { $a = $l -split ' '; Click ([int]$a[0]) ([int]$a[1]) ([int]$a[2]); Start-Sleep ([int]$a[3]); Shot "use$r-$k"; $k++ }
  & $log "start $r alive: $(-not $q.HasExited) window: '$((Get-Process -Id $q.Id -ErrorAction SilentlyContinue).MainWindowTitle)'"
  $q.CloseMainWindow() | Out-Null; Start-Sleep 8; & $log "start $r closed by itself: $($q.HasExited) $(if ($q.HasExited) { $q.ExitCode })"; Stop-Process -Id $q.Id -Force -ErrorAction SilentlyContinue; Start-Sleep 3
}
for ($r = 1; $r -le 10; $r++) { $q = Start-Process $exe.FullName -PassThru -WorkingDirectory $exe.DirectoryName; Start-Sleep 12; & $log "short start $r alive: $(-not $q.HasExited)"; Stop-Process -Id $q.Id -Force -ErrorAction SilentlyContinue; Start-Sleep 2 }
& $log 'remove ours:'; $p = Start-Process msiexec -ArgumentList '/x', "`"$msi`"", '/qn' -Wait -PassThru; & $log "exit $($p.ExitCode)"; & $log (Apps)
Get-ChildItem $env:LOCALAPPDATA -Directory | Where-Object Name -match 'mixxx|ub.ros' | ForEach-Object { & $log "  data $($_.FullName)"; Get-ChildItem $_.FullName -Filter 'mixxx.log*' | Copy-Item -Destination { "out\" + $_.Name + '.txt' } }
Get-Content out\result.txt
