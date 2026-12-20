param([int]$Port = 4445)

$c = New-Object Net.Sockets.TcpClient('127.0.0.1', $Port)
$s = $c.GetStream()
$sr = New-Object IO.StreamReader($s)
$sw = New-Object IO.StreamWriter($s)
$sw.AutoFlush = $true
$null = $sr.ReadLine()
$sw.WriteLine('{"execute":"qmp_capabilities"}')
$null = $sr.ReadLine()

function Send-Ev([string]$json) {
    $sw.WriteLine($json)
    $null = $sr.ReadLine()
}

function DoMove([int]$dx, [int]$dy, [int]$times) {
    $ev = @()
    for ($i = 0; $i -lt $times; $i++) {
        if ($dx -ne 0) { $ev += '{"type":"rel","data":{"axis":"x","value":' + $dx + '}}' }
        if ($dy -ne 0) { $ev += '{"type":"rel","data":{"axis":"y","value":' + $dy + '}}' }
    }
    $j = '{"execute":"input-send-event","arguments":{"events":[' + ($ev -join ',') + ']}}'
    Send-Ev $j
    Start-Sleep -Milliseconds 120
}

# 1. 推到左上角
DoMove -127 -127 12
Start-Sleep -Milliseconds 300
# 2. 移到服务窗口关闭按钮 (808, 28)
DoMove 100 0 8
DoMove 8 0 1
DoMove 0 28 1
Start-Sleep -Milliseconds 400
# 3. 左键点击
Send-Ev '{"execute":"input-send-event","arguments":{"events":[{"type":"btn","data":{"down":true,"button":"left"}}]}}'
Start-Sleep -Milliseconds 120
Send-Ev '{"execute":"input-send-event","arguments":{"events":[{"type":"btn","data":{"down":false,"button":"left"}}]}}'
Start-Sleep -Milliseconds 900

Send-Ev '{"execute":"screendump","arguments":{"filename":"E:/OSDev/myos/shots/click1.ppm"}}'
Start-Sleep -Milliseconds 1200
$c.Close()
Write-Output 'done'

