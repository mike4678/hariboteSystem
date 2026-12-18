param(
	[string]$Cmds = 'cn',
	[string]$Images = 'z1.png',
	[int]$BootWait = 26,
	[int]$After = 4000
)
# 用 QEMU monitor(stdio) 的 sendkey 向 guest 注入键盘，绕开 Windows 焦点问题
Add-Type -AssemblyName System.Drawing
Add-Type @"
using System;using System.Runtime.InteropServices;using System.Text;
public class QW {
  public delegate bool EnumProc(IntPtr h, IntPtr l);
  [DllImport("user32.dll")] public static extern bool EnumWindows(EnumProc cb, IntPtr l);
  [DllImport("user32.dll")] public static extern int GetClassName(IntPtr h, StringBuilder s, int n);
  [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern bool BringWindowToTop(IntPtr h);
  [DllImport("user32.dll")] public static extern bool ClientToScreen(IntPtr h, ref P p);
  [StructLayout(LayoutKind.Sequential)] public struct P { public int X, Y; }
}
"@

$psi = New-Object System.Diagnostics.ProcessStartInfo
$psi.FileName = 'E:\OSDev\z_tools\qemu\qemu.exe'
$psi.Arguments = '-L E:\OSDev\z_tools\qemu -m 128 -localtime -std-vga -hda E:\OSDev\myos\myos.img -boot c -monitor stdio'
$psi.WorkingDirectory = 'E:\OSDev\z_tools\qemu'
$psi.UseShellExecute = $false
$psi.RedirectStandardInput = $true
$psi.RedirectStandardOutput = $true
$psi.RedirectStandardError = $true
try { Get-Process qemu -ErrorAction SilentlyContinue | Stop-Process -Force } catch {}
Start-Sleep -Milliseconds 800
$p = [System.Diagnostics.Process]::Start($psi)
"qemu pid $($p.Id)"

Start-Sleep $BootWait

$script:h = [IntPtr]::Zero
$cb = [QW+EnumProc] {
	param($hw, $l)
	$sb = New-Object Text.StringBuilder 256
	[void][QW]::GetClassName($hw, $sb, 256)
	if ($sb.ToString() -like '*SDL*' -and [QW]::IsWindowVisible($hw)) {
		$script:h = $hw
		return $false
	}
	return $true
}
[void][QW]::EnumWindows($cb, [IntPtr]::Zero)
$pt = New-Object QW+P
if ($script:h -ne [IntPtr]::Zero) {
	[void][QW]::SetForegroundWindow($script:h)
	[void][QW]::BringWindowToTop($script:h)
	[void][QW]::ClientToScreen($script:h, [ref]$pt)
	"client at $($pt.X),$($pt.Y)"
} else {
	'NO_WINDOW'
}

function KeyOf([char]$c) {
	if ($c -ge [char]'a' -and $c -le [char]'z') { return [string]$c }
	if ($c -ge [char]'0' -and $c -le [char]'9') { return [string]$c }
	switch ($c) {
		' ' { return 'space' }
		'.' { return 'dot' }
		'-' { return 'minus' }
		'/' { return 'slash' }
		':' { return 'shift-semicolon' }
		'_' { return 'shift-minus' }
		default { return 'space' }
	}
}

$imgs = $Images -split ','
$cmds = $Cmds -split '\|'
$shotIdx = 0

function Snap([string]$name) {
	[void][QW]::SetForegroundWindow($script:h)
	Start-Sleep -Milliseconds 400
	$b = New-Object Drawing.Bitmap 1024, 768
	$g = [Drawing.Graphics]::FromImage($b)
	$g.CopyFromScreen($pt.X, $pt.Y, 0, 0, (New-Object Drawing.Size 1024, 768))
	$b.Save((Join-Path 'E:\OSDev\myos\shots' $name), [Drawing.Imaging.ImageFormat]::Png)
	$g.Dispose(); $b.Dispose()
	"shot $name"
}

for ($i = 0; $i -lt $cmds.Count; $i++) {
	$c = $cmds[$i].Trim()
	if ($c -ne '') {
		foreach ($ch in $c.ToCharArray()) {
			$p.StandardInput.WriteLine("sendkey $(KeyOf $ch)")
			$p.StandardInput.Flush()
			Start-Sleep -Milliseconds 60
		}
		$p.StandardInput.WriteLine('sendkey ret')
		$p.StandardInput.Flush()
		"sent: $c"
	}
	Start-Sleep -Milliseconds $After
	if ($shotIdx -lt $imgs.Count) {
		Snap $imgs[$shotIdx]
		$shotIdx++
	}
}
if ($shotIdx -lt $imgs.Count) {
	Snap $imgs[$shotIdx]
}
try { $p.Kill() } catch {}
'DONE'
