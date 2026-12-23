param([string]$Img, [string]$Port = 4680, [string]$Log)
# Pointer calibration probe: one small relative move per axis, then read back
# the position the guest reports on the serial log.
$ErrorActionPreference = 'Continue'
if ($Log -and (Test-Path $Log)) { Remove-Item $Log -Force }
$q = Start-Process -FilePath 'D:\Program Files\qemu\qemu-system-x86_64.exe' -ArgumentList @(
    '-m','256',"-drive","file=$Img,format=raw,if=ide,index=0",'-boot','c','-smp','4',
    '-display','none','-no-reboot','-vga','std',
    '-monitor',"tcp:127.0.0.1:$Port,server,nowait",'-serial',"file:$Log") -PassThru
Start-Sleep -Seconds 22
$c = [System.Net.Sockets.TcpClient]::new()
$ar = $c.BeginConnect('127.0.0.1', $Port, $null, $null)
if (-not $ar.AsyncWaitHandle.WaitOne(3000)) { Write-Output 'no monitor'; $q.Kill(); return }
$c.EndConnect($ar); $s = $c.GetStream()
function Send([string]$l) { $b=[Text.Encoding]::ASCII.GetBytes($l+"`n"); $s.Write($b,0,$b.Length); $s.Flush(); Start-Sleep -Milliseconds 400 }
Send 'mouse_move 40 0'
Start-Sleep -Seconds 1
Send 'mouse_move 0 40'
Start-Sleep -Seconds 1
Send 'mouse_move -100 -100'
Start-Sleep -Seconds 1
Send 'screendump E:\OSDev\myos64\shots\probe.ppm'
Start-Sleep -Seconds 2
$s.Close(); $c.Close(); if (-not $q.HasExited) { $q.Kill() }
Start-Sleep -Milliseconds 500
Get-Content $Log -Tail 14
