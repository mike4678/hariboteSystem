param(
    [int]$Smp = 4,
    [string]$Cdrom = 'E:\OSDev\myos\myos-install.iso',
    [string]$Tag = 'smoke',
    [int]$Wait = 24,
    [switch]$EmptyTray,
    [switch]$NoCd,
    [string]$Img = 'E:\OSDev\myos\myos.img',   # disk image under test
    [string]$Machine = '',    # '' = default i440fx, 'q35' = ICH9 AHCI
    [switch]$Ahci,            # put the cd on a SATA/AHCI port instead of IDE
    [string]$Keys = '',
    [int]$KeyDelay = 120,
    [string]$Clicks = '',     # "x,y" pairs separated by ';' in guest pixels
    [switch]$PressEnter
)

$ErrorActionPreference = 'Stop'
$QEMU = 'D:\Program Files\qemu\qemu-system-i386.exe'
$OUT = 'E:\OSDev\myos\shots'
New-Item -ItemType Directory -Force -Path $OUT | Out-Null

Get-Process qemu-system-i386 -ErrorAction SilentlyContinue | Stop-Process -Force
Start-Sleep -Milliseconds 500

$serial = Join-Path $OUT "$Tag.ser.log"
if (Test-Path $serial) { Remove-Item $serial -Force }

$qargs = '-L "D:\Program Files\qemu" -m 256 -smp ' + $Smp +
    ' -hda ' + $Img + ' -boot c -vga std -display none' +
    ' -serial "file:' + $serial + '"' +
    ' -qmp tcp:127.0.0.1:4449,server,nowait'
if ($NoCd) {
    # nothing at all on the secondary channel
} elseif ($EmptyTray) {
    if ($Ahci) {
        if ($Machine -eq '') { $qargs += ' -device ich9-ahci,id=ahci' }
        $qargs += ' -drive if=none,id=cd0,media=cdrom -device ide-cd,bus=ahci.1,drive=cd0'
    } else {
        $qargs += ' -drive if=none,id=cd0,media=cdrom -device ide-cd,drive=cd0'
    }
} else {
    if ($Ahci) {
        if ($Machine -eq '') { $qargs += ' -device ich9-ahci,id=ahci' }
        $qargs += ' -drive if=none,id=cd0,media=cdrom,file="' + $Cdrom +
            '" -device ide-cd,bus=ahci.1,drive=cd0'
    } else {
        $qargs += ' -cdrom "' + $Cdrom + '"'
    }
}
if ($Machine -ne '') { $qargs += ' -machine ' + $Machine }

$p = Start-Process -FilePath $QEMU -ArgumentList $qargs -PassThru
"qemu pid $($p.Id) smp=$Smp tag=$Tag"
Start-Sleep -Seconds $Wait

# ---- QMP session ----
$c = New-Object Net.Sockets.TcpClient('127.0.0.1', 4449)
$s = $c.GetStream()
$sr = New-Object IO.StreamReader($s)
$sw = New-Object IO.StreamWriter($s)
$sw.AutoFlush = $true
$null = $sr.ReadLine()
$sw.WriteLine('{"execute":"qmp_capabilities"}')
$null = $sr.ReadLine()

# QMP interleaves asynchronous events with command replies; reading a single
# line per command desyncs the stream and the next reply is then a stale
# event, which silently turns later commands into no-ops.  Always read until
# an actual return/error line shows up.
function ReadReply() {
    for ($i = 0; $i -lt 50; $i++) {
        $l = $sr.ReadLine()
        if ($null -eq $l) { return '' }
        if ($l -match '"(return|error)"') { return $l }
    }
    return ''
}

function Send-Ev([string]$json) {
    $sw.WriteLine($json)
    $null = ReadReply
}

function Hmp([string]$cmd) {
    $sw.WriteLine('{"execute":"human-monitor-command","arguments":{"command-line":"' + $cmd + '"}}')
    $r = ReadReply
    Add-Content -Path (Join-Path $OUT "$Tag.hmp.log") -Value ($cmd + ' => ' + $r)
}

function Shot([string]$name) {
    $ppm = Join-Path $OUT "$name.ppm"
    if (Test-Path $ppm) { Remove-Item $ppm -Force }
    Send-Ev ('{"execute":"screendump","arguments":{"filename":"' + ($ppm -replace '\\', '/') + '"}}')
    Start-Sleep -Milliseconds 900
    $png = Join-Path $OUT "$name.png"
    python -c "from PIL import Image; Image.open(r'$ppm').save(r'$png')"
    "shot $png"
}

function Key([string]$k) {
    Hmp "sendkey $k"
    Start-Sleep -Milliseconds $KeyDelay
}

if ($PressEnter) {
    Key 'ret'
    Start-Sleep -Milliseconds 3500
    Shot "$Tag-login"
}

# absolute pointer through the monitor.  The guest polls the 8042 output buffer
# in small batches, so the deltas have to be fed slowly: a single huge jump
# overflows the PS/2 queue and the leftover bytes keep dragging the pointer
# back to the corner after the follow up move.
# The guest drops PS/2 packets when a burst arrives faster than its poll loop
# drains them, and the exact cursor position then differs from what we asked
# for.  So probe the real position (the arrow is a fixed bitmap, easy to find
# with a template match) and correct until it lands on the target.
$Tpl = 'E:\OSDev\myos\tools\cursor_tpl.png'
$Cur = 'E:\OSDev\myos\tools\cursor.py'

function GetPos() {
    $ppm = Join-Path $OUT '_probe.ppm'
    $png = Join-Path $OUT '_probe.png'
    if (Test-Path $ppm) { Remove-Item $ppm -Force }
    Send-Ev ('{"execute":"screendump","arguments":{"filename":"' + ($ppm -replace '\\', '/') + '"}}')
    Start-Sleep -Milliseconds 700
    python -c "from PIL import Image; Image.open(r'$ppm').save(r'$png')"
    $r = python $Cur $png $Tpl
    $p = ($r -split '\s+')
    if ($p.Count -lt 2) { return @(-1, -1) }
    return @([int]$p[0], [int]$p[1])
}

function MoveAbs([int]$tx, [int]$ty) {
    for ($i = 0; $i -lt 12; $i++) {
        $p = GetPos
        $cx = $p[0]; $cy = $p[1]
        if ($cx -lt 0) { return }
        $dx = $tx - $cx
        $dy = $ty - $cy
        if ([Math]::Abs($dx) -le 3 -and [Math]::Abs($dy) -le 3) { return }
        $mx = [Math]::Max(-120, [Math]::Min(120, $dx))
        $my = [Math]::Max(-120, [Math]::Min(120, $dy))
        Hmp ("mouse_move $mx $my")
        Start-Sleep -Milliseconds 450
    }
}

function Click([int]$x, [int]$y) {
    MoveAbs $x $y
    Hmp 'mouse_button 1'
    Start-Sleep -Milliseconds 90
    Hmp 'mouse_button 0'
    Start-Sleep -Milliseconds 350
}

Shot "$Tag-boot"

if ($Keys -ne '') {
    foreach ($ch in $Keys.ToCharArray()) {
        switch -Regex ($ch) {
            '[a-z]' { Key ([string]$ch) }
            '[0-9]' { Key ([string]$ch) }
            ' ' { Key 'spc' }
            '\\.' { Key 'dot' }
            '\\-' { Key 'minus' }
            '\\\\' { Key 'backslash' }
            ':' { Key 'shift-semicolon' }
            default { }
        }
    }
    Start-Sleep -Milliseconds 1500
    Shot "$Tag-keys"
}

if ($Clicks -ne '') {
    foreach ($pair in ($Clicks -split ';')) {
        if ($pair -match '^\s*shot:(\S+)\s*$') {
            Shot "$Tag-$($Matches[1])"
            continue
        }
        if ($pair -match '^\s*w\s*:\s*(\d+)\s*$') {
            Start-Sleep -Milliseconds ([int]$Matches[1])
            continue
        }
        if ($pair -match '^\s*k\s*:\s*(\S+)\s*$') {
            Key $Matches[1]
            continue
        }
        if ($pair -match '^\s*h\s*:\s*(.+?)\s*$') {
            Hmp $Matches[1]
            Start-Sleep -Milliseconds 700
            continue
        }
        if ($pair -match '^\s*c\s*:?\s*(\d+)\s*,\s*(\d+)\s*$') {
            Click ([int]$Matches[1]) ([int]$Matches[2])
            continue
        }
        if ($pair -match '^\s*d\s*:?\s*(\d+)\s*,\s*(\d+)\s*$') {
            $px = [int]$Matches[1]; $py = [int]$Matches[2]
            MoveAbs $px $py
            Hmp 'mouse_button 1'
            Start-Sleep -Milliseconds 60
            Hmp 'mouse_button 0'
            Start-Sleep -Milliseconds 110
            Hmp 'mouse_button 1'
            Start-Sleep -Milliseconds 60
            Hmp 'mouse_button 0'
            Start-Sleep -Milliseconds 1400
        } elseif ($pair -match '^\s*(\d+)\s*,\s*(\d+)\s*$') {
            Click ([int]$Matches[1]) ([int]$Matches[2])
        }
    }
    Start-Sleep -Milliseconds 1200
    Shot "$Tag-click"
}

$c.Close()
Start-Sleep -Milliseconds 300
try { $p.Kill() } catch {}
Start-Sleep -Milliseconds 500
'--- serial tail ---'
if (Test-Path $serial) { Get-Content $serial -Tail 40 }
'DONE'
