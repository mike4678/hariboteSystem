param([string]$Img, [string]$Out, [int]$Port = 4612, [string]$Log, [int]$Warm = 22)
# Line-editor / extended-key / mouse test for Alpha 1.77.
# Types "abc", walks the cursor left twice, inserts X, presses Enter,
# recalls history with Up, then drops a mouse click and moves the pointer.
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
function Send([string]$line) {
    $b = [Text.Encoding]::ASCII.GetBytes($line + "`n")
    $s.Write($b, 0, $b.Length)
    $s.Flush()
    Start-Sleep -Milliseconds 130
}
Start-Sleep -Seconds 2

# mouse first (it logs a one-off line), so nothing prints while typing
Send 'mouse_button 1'
Send 'mouse_move 200 120'
Send 'mouse_button 0'
Start-Sleep -Milliseconds 500

# line 1: type "abc", then left, left, insert "X" -> "aXbc"
foreach ($k in @('a','b','c')) { Send "sendkey $k" }
Send 'sendkey left'
Send 'sendkey left'
Send 'sendkey shift-x'
Send 'sendkey ret'
Start-Sleep -Milliseconds 400

# line 2: press Up to recall the previous line, then append "77"
Send 'sendkey up'
Start-Sleep -Milliseconds 300
Send 'sendkey 7'
Send 'sendkey 7'
Send 'sendkey ret'
Start-Sleep -Milliseconds 400

# line 3: type "keep", Home, Delete twice (removes "ke")
foreach ($k in @('k','e','e','p')) { Send "sendkey $k" }
Send 'sendkey home'
Send 'sendkey delete'
Send 'sendkey delete'
Start-Sleep -Seconds 1

Send "screendump $Out"
Start-Sleep -Seconds 2
$s.Close(); $s.Dispose(); $c.Close(); $c.Dispose()
if (-not $q.HasExited) { $q.Kill() }
Start-Sleep -Milliseconds 600
if (Test-Path $Out) { Write-Output ("dumped " + $Out + " " + (Get-Item $Out).Length) } else { Write-Output 'no dump' }
