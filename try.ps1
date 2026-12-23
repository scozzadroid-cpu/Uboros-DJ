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
Run 'plain' 20
Copy-Item mesa\x64\*.dll $exe.DirectoryName
Run 'mesa' 40
Run 'again' 30
Get-ChildItem $env:LOCALAPPDATA -Directory | Where-Object Name -match 'mixxx|ub.ros' | ForEach-Object { & $log "  data $($_.FullName)"; Get-ChildItem $_.FullName -Filter 'mixxx.log*' | Copy-Item -Destination { "out\" + $_.Name + '.txt' } }
Get-Content out\result.txt
