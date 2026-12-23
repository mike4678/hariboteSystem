param([string]$Img = 'myos64.img', [string]$Out = 'E:\OSDev\myos64\shots\m4b', [int]$Port = 4740, [string]$Log = 'E:\OSDev\myos64\shots\m4b-ui.log', [int]$Warm = 24)
# M4b user-mode window test (Alpha 1.80).
#
# The ring-3 app owns the body of its window: it allocates a buffer, draws into
# it and hands the pixels over with SYS_WM_BLIT. So the clicks below are checked
# by looking at pixels only the ring-3 side could have written (red marks at the
# click points, a green band whose width tracks the click count), and the close
# button is checked by the window disappearing when the app exits on its own.
#
# Pointer model is the same as shelltest.ps1: relative PS/2 packets, inverted Y,
# the tracker walks <=100 px per step.
$ErrorActionPreference = 'Continue'
foreach ($f in @($Out + '.s1.ppm', $Out + '.s2.ppm', $Out + '.s3.ppm', $Out + '.s4.ppm', $Out + '.s5.ppm')) { if (Test-Path $f) { Remove-Item $f -Force } }
if (Test-Path $Log) { Remove-Item $Log -Force }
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
function Key([string]$k) { Send "sendkey $k"; Start-Sleep -Milliseconds 170 }
function Shot([string]$path) { Send "screendump $path"; Start-Sleep -Seconds 2; Write-Output ("shot " + $path) }

Start-Sleep -Seconds 2

# 1. the window as the ring-3 app left it: border ring, background, empty band
Shot ($Out + '.s1.ppm')

# 2. two clicks inside the body -> two red marks, band widens to 2*16 px
MoveTo 560 300
Click
MoveTo 700 380
Click
Start-Sleep -Milliseconds 700
Shot ($Out + '.s2.ppm')

# 3. caption close button -> CLOSE event -> the app exits -> window goes away
MoveTo 834 154
Click
Start-Sleep -Milliseconds 900
Shot ($Out + '.s3.ppm')

# 4. the other way in: desktop icon "Files" -> Enter on APPS -> C:\APPS
MoveTo 60 320
Click
MoveTo 60 320
Click
Start-Sleep -Milliseconds 500
Key ret
Start-Sleep -Milliseconds 600
Shot ($Out + '.s4.ppm')

# 5. Enter on PAINT.EXE -> the file manager spawns the ring-3 image, which opens
#    its own window (cascaded next to where the first one was)
Key down
Key down
Key ret
Start-Sleep -Milliseconds 1200
Shot ($Out + '.s5.ppm')

$s.Close(); $s.Dispose(); $c.Close(); $c.Dispose()
if (-not $q.HasExited) { $q.Kill() }
Start-Sleep -Milliseconds 600
foreach ($f in @($Out + '.s1.ppm', $Out + '.s2.ppm', $Out + '.s3.ppm', $Out + '.s4.ppm', $Out + '.s5.ppm')) {
    if (Test-Path $f) { Write-Output ("dumped " + $f + " " + (Get-Item $f).Length) } else { Write-Output ("missing " + $f) }
}
