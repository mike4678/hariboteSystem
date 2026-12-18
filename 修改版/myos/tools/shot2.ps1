param([string]$Out = 'E:\OSDev\myos\shots\s.png', [int]$TopMost = 1)
Add-Type -AssemblyName System.Drawing
Add-Type @"
using System;using System.Runtime.InteropServices;using System.Text;
public class QS {
  public delegate bool EnumProc(IntPtr h, IntPtr l);
  [DllImport("user32.dll")] public static extern bool EnumWindows(EnumProc cb, IntPtr l);
  [DllImport("user32.dll")] public static extern int GetClassName(IntPtr h, StringBuilder s, int n);
  [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
  [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern bool BringWindowToTop(IntPtr h);
  [DllImport("user32.dll")] public static extern bool ClientToScreen(IntPtr h, ref POINT p);
  [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr h, ref RECT r);
  [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr h, IntPtr after, int x, int y, int cx, int cy, uint flags);
  [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr h, int cmd);
  [StructLayout(LayoutKind.Sequential)] public struct POINT { public int X, Y; }
  [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L, T, R, B; }
}
"@
$script:found = [IntPtr]::Zero
$cb = [QS+EnumProc]{ param($h, $l)
  $sb = New-Object Text.StringBuilder 256
  [void][QS]::GetClassName($h, $sb, 256)
  if ($sb.ToString() -like '*SDL*' -and [QS]::IsWindowVisible($h)) { $script:found = $h; return $false }
  return $true }
[void][QS]::EnumWindows($cb, [IntPtr]::Zero)
$h = $script:found
if ($h -eq [IntPtr]::Zero) { 'NO_WINDOW'; exit 1 }
if ($TopMost -ne 0) { [void][QS]::SetWindowPos($h, [IntPtr](-1), 0, 0, 0, 0, 0x0003) }
[void][QS]::ShowWindow($h, 9)
[void][QS]::BringWindowToTop($h)
[void][QS]::SetForegroundWindow($h)
Start-Sleep -Milliseconds 600
$r = New-Object QS+RECT
[void][QS]::GetClientRect($h, [ref]$r)
$pt = New-Object QS+POINT
[void][QS]::ClientToScreen($h, [ref]$pt)
$w = $r.R - $r.L
$ht = $r.B - $r.T
if ($w -le 0 -or $ht -le 0) { 'BAD_RECT'; exit 1 }
$b = New-Object Drawing.Bitmap $w, $ht
$g = [Drawing.Graphics]::FromImage($b)
$g.CopyFromScreen($pt.X, $pt.Y, 0, 0, (New-Object Drawing.Size $w, $ht))
$b.Save($Out, [Drawing.Imaging.ImageFormat]::Png)
$g.Dispose(); $b.Dispose()
"SHOT $Out ${w}x${ht}"
