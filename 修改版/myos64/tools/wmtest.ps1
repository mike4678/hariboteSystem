param([string]$Img, [string]$Out, [int]$Port = 4670, [string]$Log, [int]$Warm = 24)
# M3 window-manager interaction test (Alpha 1.78).
#
# The PS/2 pointer is relative-only, so the script tracks where the pointer is
# and walks to each target in <=100 px steps. Boot leaves the pointer parked at
# the centre (640,512) -- cursor_redraw() puts it there -- so the initial
# position is deterministic. Steps are small because QEMU drains its relative
# queue one packet at a time.
$ErrorActionPreference = 'Continue'
if (Test-Path $Out) { Remove-Item $Out -Force }
if ($Log -and (Test-Path $Log)) { Remove-Item $Log -Force }
$a = @('-m','256',"-drive","file=$Img,format=raw,if=ide,index=0",'-boot','c','-smp','4',
       '-display','none','-no-reboot','-vga','std',
       '-monitor',"tcp:127.0.0.1:$Port,server,nowait",'-serial',"file:$Log")
$q = Start-Process -FilePath 'D:\Program Files\qemu\qemu-system-x86_64.exe' -ArgumentList $a -PassThru
Start-Sleep -Seconds $Warm

$c = [System.Net.Sockets.TcpClient]::new()
$ar = $c.BeginConnect('127.0.0.1', $Port, $null, $null)
if (-not $ar.AsyncWaitHandle.WaitOne(3000)) { Write-Output 'monitor not reachable'; if (-not $q.HasExited) { $q.Kill() }; return }
$c.EndConnect($ar)
$s = $c.GetStream()
$cx = 640; $cy = 512

function Send([string]$line) {
    $b = [Text.Encoding]::ASCII.GetBytes($line + "`n")
    $s.Write($b, 0, $b.Length)
    $s.Flush()
    Start-Sleep -Milliseconds 110
}
function MoveTo([int]$x, [int]$y) {
    $dx = $x - $cx
    $dy = $y - $cy
    while ($dx -ne 0 -or $dy -ne 0) {
        $sx = [Math]::Max(-100, [Math]::Min(100, $dx))
        $sy = [Math]::Max(-100, [Math]::Min(100, $dy))
        Send "mouse_move $sx $sy"
        Start-Sleep -Milliseconds 70
        $dx -= $sx
        $dy -= $sy
    }
    $script:cx = $x
    $script:cy = $y
    Start-Sleep -Milliseconds 200
}
function DragTo([int]$x, [int]$y) {
    $dx = $x - $cx
    $dy = $y - $cy
    while ($dx -ne 0 -or $dy -ne 0) {
        $sx = [Math]::Max(-100, [Math]::Min(100, $dx))
        $sy = [Math]::Max(-100, [Math]::Min(100, $dy))
        Send "mouse_move $sx $sy"
        Start-Sleep -Milliseconds 90
        $dx -= $sx
        $dy -= $sy
    }
    $script:cx = $x
    $script:cy = $y
}
function Click() {
    Send 'mouse_button 1'
    Start-Sleep -Milliseconds 150
    Send 'mouse_button 0'
    Start-Sleep -Milliseconds 300
}
function Shot([string]$path) {
    Send "screendump $path"
    Start-Sleep -Seconds 2
    Write-Output ("shot " + $path)
}

Start-Sleep -Seconds 2

# 1. click the System window's title bar: focus + raise
MoveTo 1000 55
Click
Shot "$Out.b1.ppm"

# 2. drag it by the title bar so it covers part of the console window
MoveTo 1000 55
Send 'mouse_button 1'
Start-Sleep -Milliseconds 150
DragTo 640 300
Start-Sleep -Milliseconds 400
Send 'mouse_button 0'
Start-Sleep -Milliseconds 500
Shot "$Out.b2.ppm"

# 3. click the console title bar: it must come to the front again
MoveTo 300 55
Click
Shot "$Out.b3.ppm"

# 4. resize the Aero window from its bottom-right corner
MoveTo 1252 698
Send 'mouse_button 1'
Start-Sleep -Milliseconds 150
DragTo 1052 548
Start-Sleep -Milliseconds 400
Send 'mouse_button 0'
Start-Sleep -Milliseconds 600
Shot "$Out.b4.ppm"

# 5. close the Aero window (now 256x178 at 800,372 -> close button ~1039,385)
MoveTo 1039 385
Click
Start-Sleep -Milliseconds 600

# 6. minimize the System window (dragged to 440,285 -> minimize button ~835,297)
MoveTo 835 297
Click
Start-Sleep -Milliseconds 600
Shot "$Out.b5.ppm"

# 7. restore it from the task strip (second button)
MoveTo 220 1000
Click
Start-Sleep -Milliseconds 600

# 8. maximize the console window (zoom button at 24,40,760,660 -> ~745,53)
MoveTo 745 53
Click
Start-Sleep -Milliseconds 900
Shot "$Out.b6.ppm"

# 9. restore it (maximized at 2,2,1276,978 -> zoom button ~1239,13)
MoveTo 1239 13
Click
Start-Sleep -Milliseconds 900
Shot "$Out.b7.ppm"

# 10. alt-tab once
Send 'sendkey alt-tab'
Start-Sleep -Milliseconds 700
Shot $Out

$s.Close(); $s.Dispose(); $c.Close(); $c.Dispose()
if (-not $q.HasExited) { $q.Kill() }
Start-Sleep -Milliseconds 600
if (Test-Path $Out) { Write-Output ("dumped " + $Out + " " + (Get-Item $Out).Length) } else { Write-Output 'no dump' }
