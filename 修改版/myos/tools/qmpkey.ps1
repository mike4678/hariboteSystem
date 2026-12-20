param(
    [int]$Port = 4445,
    [string]$Keys = 'ret',
    [int]$WaitMs = 9000,
    [string]$Out = 'E:\OSDev\myos\shots\shot.ppm'
)
$c = New-Object Net.Sockets.TcpClient('127.0.0.1', $Port)
$s = $c.GetStream()
$sr = New-Object IO.StreamReader($s)
$sw = New-Object IO.StreamWriter($s)
$sw.AutoFlush = $true
$null = $sr.ReadLine()
$sw.WriteLine('{"execute":"qmp_capabilities"}')
$null = $sr.ReadLine()
if ($Keys -ne '') {
    $sw.WriteLine('{"execute":"send-key","arguments":{"keys":[{"type":"qcode","data":"' + $Keys + '"}]}}')
    $null = $sr.ReadLine()
}
Start-Sleep -Milliseconds $WaitMs
$sw.WriteLine('{"execute":"screendump","arguments":{"filename":"' + ($Out -replace '\\','/') + '"}}')
$null = $sr.ReadLine()
Start-Sleep -Milliseconds 1200
$c.Close()
Write-Output "shot -> $Out"
