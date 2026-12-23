param([string]$Img = 'myos64.img', [int]$Warm = 22)
# Smoke matrix: one boot per configuration, serial capture, then the same
# acceptance grep the handover list uses. Exit code = number of failed configs.
$ErrorActionPreference = 'Continue'
$qemu = 'D:\Program Files\qemu\qemu-system-x86_64.exe'
$configs = @(
    @{ n = 'smp1';      args = @('-smp','1','-m','256') },
    @{ n = 'smp2';      args = @('-smp','2','-m','256') },
    @{ n = 'smp4';      args = @('-smp','4','-m','256') },
    @{ n = 'smp8';      args = @('-smp','8','-m','256') },
    @{ n = 'smp4-m128'; args = @('-smp','4','-m','128') }
)
$fail = 0
foreach ($cfg in $configs) {
    $log = "E:\OSDev\myos64\shots\smoke-$($cfg.n).log"
    if (Test-Path $log) { Remove-Item $log -Force }
    $base = @('-drive',"file=$Img,format=raw,if=ide,index=0",'-boot','c','-display','none',
              '-no-reboot','-vga','std','-serial',"file:$log")
    $p = Start-Process -FilePath $qemu -ArgumentList ($base + $cfg.args) -PassThru
    Start-Sleep -Seconds $Warm
    if (-not $p.HasExited) { $p.Kill() }
    Start-Sleep -Milliseconds 400

    $txt = if (Test-Path $log) { Get-Content $log -Raw } else { '' }
    $need = @('Gfx             : PASS','WM              : PASS','Shell           : PASS',
              'Uwm             : PASS','Timer           : PASS','Proc            : PASS')
    $want = @()
    $missing = @()
    foreach ($k in $need) {
        if ($txt -and $txt.Contains($k)) { $want += $k.Substring(0, 8).Trim() } else { $missing += $k.Substring(0, 8).Trim() }
    }
    # Preempt needs 3+ APs by design; a 1-2 core boot must say "skipped" instead.
    if ($txt -and ($txt.Contains('Preempt         : PASS') -or $txt.Contains('Preempt         : skipped'))) {
        $want += 'Preempt'
    } else {
        $missing += 'Preempt'
    }
    $bad = @()
    foreach ($k in @('FAILED','panic','EXC ','Triple','#GP')) {
        if ($txt -and $txt.Contains($k)) { $bad += $k }
    }
    if ($missing.Count -eq 0 -and $bad.Count -eq 0) {
        Write-Output ("{0,-10} OK    ({1})" -f $cfg.n, ($want -join ','))
    } else {
        $fail++
        Write-Output ("{0,-10} FAIL  missing=[{1}] bad=[{2}]" -f $cfg.n, ($missing -join ','), ($bad -join ','))
    }
}
Write-Output "smoke failures: $fail"
exit $fail
