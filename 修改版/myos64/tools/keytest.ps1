param([string]$Img, [string]$Out, [int]$Port = 4600, [string]$Log, [int]$Warm = 20)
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
    Start-Sleep -Milliseconds 120
}
Start-Sleep -Seconds 2
foreach ($k in @('h','e','l','l','o','spc','m','y','o','s','spc','6','4')) { Send "sendkey $k" }
Send 'sendkey ret'
Start-Sleep -Milliseconds 300
Send 'mouse_move 260 140'
Start-Sleep -Milliseconds 400
Send 'mouse_move 160 90'
Start-Sleep -Milliseconds 400
Send 'mouse_move 120 60'
Start-Sleep -Seconds 2
Send "screendump $Out"
Start-Sleep -Seconds 2
$s.Close(); $s.Dispose(); $c.Close(); $c.Dispose()
if (-not $q.HasExited) { $q.Kill() }
Start-Sleep -Milliseconds 600
if (Test-Path $Out) { Write-Output ("dumped " + $Out + " " + (Get-Item $Out).Length) } else { Write-Output 'no dump' }
