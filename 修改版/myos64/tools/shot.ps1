param([string]$Img, [string]$Out, [int]$Wait = 18, [int]$Port = 4590, [string]$Log)
$ErrorActionPreference = 'Continue'
if (Test-Path $Out) { Remove-Item $Out -Force }
if ($Log -and (Test-Path $Log)) { Remove-Item $Log -Force }
$args2 = @('-m','256',"-drive","file=$Img,format=raw,if=ide,index=0",'-boot','c','-smp','4',
           '-display','none','-no-reboot','-vga','std',
           '-monitor',"tcp:127.0.0.1:$Port,server,nowait",
           '-serial',"file:$Log")
$q = Start-Process -FilePath 'D:\Program Files\qemu\qemu-system-x86_64.exe' -ArgumentList $args2 -PassThru
Start-Sleep -Seconds $Wait
try {
    $c = [System.Net.Sockets.TcpClient]::new()
    $ar = $c.BeginConnect('127.0.0.1', $Port, $null, $null)
    if ($ar.AsyncWaitHandle.WaitOne(3000)) {
        $c.EndConnect($ar)
        $s = $c.GetStream()
        $b = [Text.Encoding]::ASCII.GetBytes("screendump $Out`n")
        $s.Write($b, 0, $b.Length)
        $s.Flush()
        Start-Sleep -Seconds 2
        $s.Close()
        $s.Dispose()
    }
    $c.Close()
    $c.Dispose()
} catch { Write-Output "monitor error: $_" }
if (-not $q.HasExited) { $q.Kill() }
Start-Sleep -Milliseconds 600
if (Test-Path $Out) { Write-Output ("dumped " + $Out + " " + (Get-Item $Out).Length) } else { Write-Output 'no dump' }
