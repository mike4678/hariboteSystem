param(
    [int]$Port = 4452,
    [string]$Text = '',
    [int]$WaitMs = 2000,
    [string]$Out = 'E:\OSDev\myos\shots\t.ppm'
)
$map = @{
    'a'='a';'b'='b';'c'='c';'d'='d';'e'='e';'f'='f';'g'='g';'h'='h';'i'='i';'j'='j';
    'k'='k';'l'='l';'m'='m';'n'='n';'o'='o';'p'='p';'q'='q';'r'='r';'s'='s';'t'='t';
    'u'='u';'v'='v';'w'='w';'x'='x';'y'='y';'z'='z';'0'='0';'1'='1';'2'='2';'3'='3';
    '4'='4';'5'='5';'6'='6';'7'='7';'8'='8';'9'='9';' '='spc';'.'='dot';'-'='minus';
    '/'='slash';':'='shift-semicolon';'\'='backslash';'_'='shift-minus'
}
$c = New-Object Net.Sockets.TcpClient('127.0.0.1', $Port)
$s = $c.GetStream()
$sr = New-Object IO.StreamReader($s)
$sw = New-Object IO.StreamWriter($s)
$sw.AutoFlush = $true
$null = $sr.ReadLine()
$sw.WriteLine('{"execute":"qmp_capabilities"}')
$null = $sr.ReadLine()

function SendKey([string]$q, [bool]$shift) {
    $keys = @()
    if ($shift) { $keys += '{"type":"qcode","data":"shift"}' }
    $keys += '{"type":"qcode","data":"' + $q + '"}'
    $sw.WriteLine('{"execute":"send-key","arguments":{"keys":[' + ($keys -join ',') + ']}}')
    $null = $sr.ReadLine()
    Start-Sleep -Milliseconds 90
}

foreach ($ch in $Text.ToCharArray()) {
    $k = [string]$ch
    if ($k -eq ' ') { SendKey 'spc' $false; continue }
    if ($map.ContainsKey($k)) {
        $q = $map[$k]
        $sh = $q.StartsWith('shift-')
        if ($sh) { $q = $q.Substring(6) }
        SendKey $q $sh
    }
}
if ($Text -ne '') { SendKey 'ret' $false }
Start-Sleep -Milliseconds $WaitMs
$sw.WriteLine('{"execute":"screendump","arguments":{"filename":"' + ($Out -replace '\\','/') + '"}}')
$null = $sr.ReadLine()
Start-Sleep -Milliseconds 1200
$c.Close()
Write-Output "typed '$Text' -> $Out"
