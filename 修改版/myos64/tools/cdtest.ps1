param([string]$Img = 'myos64.img', [string]$Iso = 'E:\OSDev\myos\myos-install.iso',
      [string]$Out = 'E:\OSDev\myos64\shots\d1', [int]$Port = 4741,
      [string]$Log = 'E:\OSDev\myos64\shots\d1-ui.log', [int]$Warm = 26,
      [switch]$EmptyTray)
# D1 optical-drive test (Alpha 1.81).
#
# Phase A (serial): ATAPI enumeration -> IDENTIFY PACKET DEVICE -> READ CAPACITY
#                   -> ISO9660/Joliet mount -> root listing -> head of a file.
# Phase B (GUI):    Files -> "CD:" -> the disc root, a subdirectory, a text file
#                   in Notepad, and the deliberate refusal to run a PE32 image.
#
# Pointer model is the same as the other 64-bit tests: PS/2 relative packets,
# inverted Y, <=100 px per step, tracker kept in $cx/$cy.
$ErrorActionPreference = 'Continue'
$shots = @('.s1', '.s2', '.s3', '.s4')
foreach ($sfx in $shots) { $f = $Out + $sfx + '.ppm'; if (Test-Path $f) { Remove-Item $f -Force } }
if (Test-Path $Log) { Remove-Item $Log -Force }

$a = @('-m', '256', '-drive', "file=$Img,format=raw,if=ide,index=0", '-boot', 'c', '-smp', '4',
       '-display', 'none', '-no-reboot', '-vga', 'std',
       '-monitor', "tcp:127.0.0.1:$Port,server,nowait", '-serial', "file:$Log")
if ($EmptyTray) {
    $a += @('-drive', 'if=none,id=cd0,media=cdrom', '-device', 'ide-cd,drive=cd0')
} else {
    $a += @('-cdrom', $Iso)
}
$q = Start-Process -FilePath 'D:\Program Files\qemu\qemu-system-x86_64.exe' -ArgumentList $a -PassThru
Start-Sleep -Seconds $Warm

$c = [System.Net.Sockets.TcpClient]::new()
$ar = $c.BeginConnect('127.0.0.1', $Port, $null, $null)
if (-not $ar.AsyncWaitHandle.WaitOne(3000)) {
    Write-Output 'monitor not reachable'
    if (-not $q.HasExited) { $q.Kill() }
    return
}
$c.EndConnect($ar)
$s = $c.GetStream()
$cx = 640; $cy = 512

function Send([string]$line) {
    $b = [Text.Encoding]::ASCII.GetBytes($line + "`n")
    $s.Write($b, 0, $b.Length); $s.Flush(); Start-Sleep -Milliseconds 110
}
function MoveTo([int]$x, [int]$y) {
    $dx = $x - $cx; $dy = $y - $cy
    while ($dx -ne 0 -or $dy -ne 0) {
        $sx = [Math]::Max(-100, [Math]::Min(100, $dx))
        $sy = [Math]::Max(-100, [Math]::Min(100, $dy))
        Send "mouse_move $sx $sy"; Start-Sleep -Milliseconds 70
        $dx -= $sx; $dy -= $sy
    }
    $script:cx = $x; $script:cy = $y; Start-Sleep -Milliseconds 200
}
function Click() {
    Send 'mouse_button 1'; Start-Sleep -Milliseconds 150
    Send 'mouse_button 0'; Start-Sleep -Milliseconds 400
}
function Key([string]$k) { Send "sendkey $k"; Start-Sleep -Milliseconds 180 }
function Shot([string]$path) { Send "screendump $path"; Start-Sleep -Seconds 2; Write-Output ("shot " + $path) }

Start-Sleep -Seconds 2

# --- Phase B: Files -> CD: -------------------------------------------------
MoveTo 60 320
Click
Click
Start-Sleep -Milliseconds 600
# root list: 0 APPS, 1 README.TXT, 2 SYSTEM.INI, 3 HELLO.TXT, 4 CD:
for ($i = 0; $i -lt 4; $i++) { Key 'down' }
Key 'ret'
Start-Sleep -Milliseconds 1500
MoveTo 620 197                    # grab the Files caption so the window comes to front
Click
Start-Sleep -Milliseconds 500
Shot ($Out + '.s1.ppm')          # E:\  , four disc rows with byte sizes

Key 'down'; Key 'down'           # the subdirectory row
Key 'ret'
Start-Sleep -Milliseconds 1500
Shot ($Out + '.s2.ppm')          # E:\<dir>\

Key 'backspace'
Start-Sleep -Milliseconds 900
Key 'home'                       # first row = the sample text file
Key 'ret'
Start-Sleep -Milliseconds 1600
Shot ($Out + '.s3.ppm')          # Notepad holding the file from the disc

Key 'esc'                         # Esc closes Notepad (it holds the focus)
Start-Sleep -Milliseconds 700
MoveTo 404 1001                   # taskbar button "Files - E:\" brings Files back
Click
MoveTo 560 300                    # and click its body so the keyboard routes there
Click
Key 'home'
for ($i = 0; $i -lt 3; $i++) { Key 'down' }
Key 'ret'                        # HELLO.EXE on the disc -> refused on purpose
Start-Sleep -Milliseconds 1200
Shot ($Out + '.s4.ppm')

$s.Close(); $s.Dispose(); $c.Close(); $c.Dispose()
if (-not $q.HasExited) { $q.Kill() }
Start-Sleep -Milliseconds 600

$txt = if (Test-Path $Log) { Get-Content $Log -Raw } else { '' }
$need = @('CD              : PASS', 'ISO             : mounted', 'ISO: root entries=')
$bad = @('FAILED', 'panic', 'EXC ', 'Triple')
foreach ($k in $need) {
    if ($txt.Contains($k)) { Write-Output "serial OK   $k" } else { Write-Output "serial MISS $k" }
}
foreach ($k in $bad) {
    if ($txt.Contains($k)) { Write-Output "serial BAD  $k" }
}
foreach ($sfx in $shots) {
    $f = $Out + $sfx + '.ppm'
    if (Test-Path $f) { Write-Output ("dumped " + $f + " " + (Get-Item $f).Length) } else { Write-Output ("missing " + $f) }
}
