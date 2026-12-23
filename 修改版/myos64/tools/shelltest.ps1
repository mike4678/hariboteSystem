param([string]$Img, [string]$Out, [int]$Port = 4720, [string]$Log, [int]$Warm = 24)
# M4 desktop-shell interaction test (Alpha 1.79).
#
# Same pointer model as wmtest.ps1: the PS/2 device only reports relative
# motion (and its Y axis is inverted), so the script tracks the pointer itself
# and walks to each target in <=100 px steps. Boot parks the pointer at the
# centre (640,512), which is where the tracker starts.
#
# Everything is driven through the real input path: monitor mouse moves and
# buttons become IRQ12 packets, monitor sendkey becomes IRQ1 packets.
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
function Click() {
    Send 'mouse_button 1'
    Start-Sleep -Milliseconds 150
    Send 'mouse_button 0'
    Start-Sleep -Milliseconds 350
}
function Key([string]$k) {
    Send "sendkey $k"
    Start-Sleep -Milliseconds 170
}
function Shot([string]$path) {
    Send "screendump $path"
    Start-Sleep -Seconds 2
    Write-Output ("shot " + $path)
}

Start-Sleep -Seconds 2

# 1. desktop as it comes up: icons, taskbar, clock, console window
Shot "$Out.s1.ppm"

# 2. Start button (taskbar bottom-left) -> menu pops up
MoveTo 50 1002
Click
Shot "$Out.s2.ppm"

# 3. Start menu -> Notepad (panel top = 668, item 1 spans y 750..787)
MoveTo 150 768
Click
Start-Sleep -Milliseconds 500
Shot "$Out.s3.ppm"

# 4. type into the editor: characters, a space and a line break
Key h; Key i; Key spc; Key m; Key 4; Key ret
Key o; Key k; Key ret
Shot "$Out.s4.ppm"

# 5. desktop icon "Files": first click selects, second opens
MoveTo 60 320
Click
MoveTo 60 320
Click
Start-Sleep -Milliseconds 500
Shot "$Out.s5.ppm"

# 6. Files: Down to README.TXT, Enter opens it in Notepad
Key down
Key ret
Start-Sleep -Milliseconds 600
Shot "$Out.s6.ppm"

# 7. close the Notepad window from its caption button (300,120 720x520)
MoveTo 1006 133
Click
Start-Sleep -Milliseconds 600
Shot "$Out.ppm"
Copy-Item "$Out.ppm" "$Out.s7.ppm" -Force

$s.Close(); $s.Dispose(); $c.Close(); $c.Dispose()
if (-not $q.HasExited) { $q.Kill() }
Start-Sleep -Milliseconds 600
if (Test-Path "$Out.ppm") { Write-Output ("dumped " + $Out + ".ppm " + (Get-Item "$Out.ppm").Length) } else { Write-Output 'no dump' }
