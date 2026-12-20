param(
    [int]$Port = 4445,
    [string]$Seq = 'ret',              # 用 | 分隔每次按键，用 - 连接同时按下的键
    [int]$GapMs = 120,
    [int]$WaitMs = 1500,
    [string]$Out = 'E:\OSDev\myos\shots\shot.ppm',
    [switch]$NoShot
)
$c = New-Object Net.Sockets.TcpClient('127.0.0.1', $Port)
$s = $c.GetStream()
$sr = New-Object IO.StreamReader($s)
$sw = New-Object IO.StreamWriter($s)
$sw.AutoFlush = $true
$null = $sr.ReadLine()
$sw.WriteLine('{"execute":"qmp_capabilities"}')
$null = $sr.ReadLine()
foreach ($stroke in $Seq.Split('|')) {
    if ($stroke -eq '') { continue }
    if ($stroke -eq 'sleep') { Start-Sleep -Milliseconds 800; continue }
    $keys = @()
    foreach ($k in $stroke.Split('-')) {
        $keys += '{"type":"qcode","data":"' + $k + '"}'
    }
    $cmd = '{"execute":"send-key","arguments":{"keys":[' + ($keys -join ',') + ']}}'
    $sw.WriteLine($cmd)
    $null = $sr.ReadLine()
    Start-Sleep -Milliseconds $GapMs
}
Start-Sleep -Milliseconds $WaitMs
if (-not $NoShot) {
    $sw.WriteLine('{"execute":"screendump","arguments":{"filename":"' + ($Out -replace '\\','/') + '"}}')
    $null = $sr.ReadLine()
    Start-Sleep -Milliseconds 1500
}
$c.Close()
Write-Output "done -> $Out"
