# ============================================================
#  MyOS 64 build script  (MSVC x86-64 + nasm + PE->flat)
# ============================================================
$ErrorActionPreference = 'Stop'

$root  = 'E:\OSDev\myos64'
$nasm  = 'E:\OSDev\tools\nasm\nasm-2.16.03\nasm.exe'
$vsRoot = 'D:\Program Files\Microsoft Visual Studio\2019\Professional'
$msvc  = (Get-ChildItem "$vsRoot\VC\Tools\MSVC" -Directory | Sort-Object Name -Descending | Select-Object -First 1).FullName
$cl    = "$msvc\bin\Hostx64\x64\cl.exe"
$link  = "$msvc\bin\Hostx64\x64\link.exe"
$inc1  = "$msvc\include"
$prog86 = 'C:\Program Files (x86)\Windows Kits\10\Include'
$ucrt  = Get-ChildItem $prog86 -Directory -ErrorAction SilentlyContinue |
         Where-Object { $_.Name -like '10.*' } | Sort-Object Name -Descending | Select-Object -First 1

foreach ($p in @($nasm,$cl,$link)) { if (-not (Test-Path $p)) { throw "missing: $p" } }

$objDir = Join-Path $root 'obj'
New-Item -ItemType Directory -Force -Path $objDir | Out-Null
Remove-Item "$objDir\*.obj","$objDir\*.bin","$objDir\*.exe" -ErrorAction SilentlyContinue

Write-Host "[1/6] assembling asm64 + AP trampoline"
& $nasm -f win64 -o (Join-Path $objDir 'asm64.obj') (Join-Path $root 'kernel\asm64.asm')
if ($LASTEXITCODE -ne 0) { throw "asm64.asm failed" }
& $nasm -f bin -o (Join-Path $objDir 'trampoline.bin') (Join-Path $root 'boot\trampoline.asm')
if ($LASTEXITCODE -ne 0) { throw "trampoline.asm failed" }

# embed trampoline as a C header so the BSP can copy it to low memory
$tb = [IO.File]::ReadAllBytes((Join-Path $objDir 'trampoline.bin'))
$hex = ($tb | ForEach-Object { '0x{0:X2}' -f $_ }) -join ','
$hdr = "static const unsigned char trampoline_bin[] = {$hex};`nstatic const unsigned int trampoline_len = $($tb.Length);`n"
[IO.File]::WriteAllText((Join-Path $objDir 'trampoline_data.h'), $hdr)

Write-Host "[2/6] compiling C with MSVC (x64)"
$incArgs = @("/I$inc1", "/I$objDir")
if ($ucrt) {
    $incArgs += "/I$($ucrt.FullName)\ucrt"
    $incArgs += "/I$($ucrt.FullName)\shared"
}
$cflags = @('/nologo','/c','/O2','/GS-','/GR-','/EHs-c-','/Gy-','/TC','/std:c11',
            '/W3','/wd4100','/wd4189','/wd4701') + $incArgs
$objs = @((Join-Path $objDir 'asm64.obj'))
foreach ($src in Get-ChildItem (Join-Path $root 'kernel') -Filter *.c) {
    $obj = Join-Path $objDir ($src.BaseName + '.obj')
    & $cl @cflags "/Fo$obj" $src.FullName
    if ($LASTEXITCODE -ne 0) { throw "compile failed: $($src.Name)" }
    $objs += $obj
}

Write-Host "[3/6] linking (base 0x18000, no CRT)"
$exe = Join-Path $objDir 'kernel.exe'
& $link /nologo /OUT:$exe /SUBSYSTEM:CONSOLE /NODEFAULTLIB /ENTRY:kmain `
        /BASE:0x20000 /FIXED /ALIGN:0x1000 /FILEALIGN:0x200 /MACHINE:X64 `
        /DYNAMICBASE:NO /NXCOMPAT:NO /LARGEADDRESSAWARE @objs
if ($LASTEXITCODE -ne 0) { throw "link failed" }

Write-Host "[4/6] PE -> flat"
$flatOut = & python (Join-Path $root 'tools\pe2flat.py') $exe (Join-Path $objDir 'kernel.bin')
$flatOut | ForEach-Object { Write-Host "      $_" }
$entryLine = $flatOut | Where-Object { $_ -like 'ENTRY_VA=*' }
if (-not $entryLine) { throw "cannot read entry point" }
$entryVA = $entryLine.Substring(9)
Write-Host "      entry VA = $entryVA"

Write-Host "[5/6] assembling boot stages"
& $nasm -f bin -o (Join-Path $root 'boot\mbr.bin') (Join-Path $root 'boot\mbr.asm')
if ($LASTEXITCODE -ne 0) { throw "mbr.asm failed" }
& $nasm -f bin "-DKERNEL_ENTRY=$entryVA" -o (Join-Path $root 'boot\head.bin') (Join-Path $root 'boot\head.asm')
if ($LASTEXITCODE -ne 0) { throw "head.asm failed" }

Write-Host "[6/6] building disk image"
$mbrB  = [IO.File]::ReadAllBytes((Join-Path $root 'boot\mbr.bin'))
$headB = [IO.File]::ReadAllBytes((Join-Path $root 'boot\head.bin'))
$kernB = [IO.File]::ReadAllBytes((Join-Path $objDir 'kernel.bin'))

if ($mbrB.Length -ne 512)  { throw "mbr must be 512 bytes, got $($mbrB.Length)" }
if ($headB.Length -ne 0x10000) { throw "head must be 65536 bytes, got $($headB.Length)" }
if ($kernB.Length -gt 0x180000) { throw "kernel too big for payload slot" }

$payload = New-Object byte[] ($headB.Length + $kernB.Length)
[Array]::Copy($headB, 0, $payload, 0, $headB.Length)
[Array]::Copy($kernB, 0, $payload, $headB.Length, $kernB.Length)

# pad payload to whole 64 sectors (32 KB) so int13 chunking stays aligned
$chunkBytes = 64 * 512
$payloadLen = [int]([math]::Ceiling($payload.Length / $chunkBytes) * $chunkBytes)
$imgSize = 512 + 2048 * 512            # MBR + 1 MB image (TOTAL_SEC=256 read window)
if ($payloadLen -gt $imgSize - 512) { throw "payload does not fit in 4 MB window" }
$img = New-Object byte[] $imgSize
[Array]::Copy($mbrB, 0, $img, 0, 512)
[Array]::Copy($payload, 0, $img, 512, $payload.Length)

$imgPath = Join-Path $root 'myos64.img'
[IO.File]::WriteAllBytes($imgPath, $img)

Write-Host ""
Write-Host "kernel.bin : $($kernB.Length) bytes"
Write-Host "entry VA   : $entryVA"
Write-Host "image      : $($img.Length) bytes ($([math]::Round($img.Length/1MB,2)) MB) -> $imgPath"
Write-Host "OK"


