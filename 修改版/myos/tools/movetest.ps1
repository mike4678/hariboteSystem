param([string]$Img='E:\OSDev\myos\myos.img',[string]$Shot='E:\OSDev\myos\shots',[int]$Wait=18)
Add-Type -AssemblyName System.Windows.Forms
Add-Type -AssemblyName System.Drawing
Add-Type @"
using System;using System.Runtime.InteropServices;using System.Text;
public class W2 {
  public delegate bool EnumProc(IntPtr h, IntPtr l);
  [DllImport("user32.dll")] public static extern bool EnumWindows(EnumProc cb, IntPtr l);
  [DllImport("user32.dll")] public static extern int GetClassName(IntPtr h, StringBuilder s, int n);
  [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
  [DllImport("user32.dll")] public static extern bool GetCursorPos(out POINT p);
  [DllImport("user32.dll")] public static extern bool ClientToScreen(IntPtr h, ref POINT p);
  [DllImport("user32.dll")] public static extern void mouse_event(uint f, int dx, int dy, uint d, IntPtr e);
  [StructLayout(LayoutKind.Sequential)] public struct POINT { public int X, Y; }
}
"@
$script:found=[IntPtr]::Zero
$cb=[W2+EnumProc]{ param($h,$l)
  $sb=New-Object Text.StringBuilder 256
  [void][W2]::GetClassName($h,$sb,256)
  if($sb.ToString() -like '*SDL*' -and [W2]::IsWindowVisible($h)){ $script:found=$h; return $false }
  return $true }
[void][W2]::EnumWindows($cb,[IntPtr]::Zero)
$h=$script:found
if($h -eq [IntPtr]::Zero){ 'NO_WINDOW'; exit 1 }
$pt=New-Object W2+POINT
[void][W2]::ClientToScreen($h,[ref]$pt)
"CLIENT $($pt.X),$($pt.Y)"
[void][W2]::SetForegroundWindow($h); Start-Sleep -Milliseconds 800
$b=New-Object Drawing.Bitmap 1024,768; $g=[Drawing.Graphics]::FromImage($b); $g.CopyFromScreen($pt.X,$pt.Y,0,0,(New-Object Drawing.Size 1024,768)); $b.Save((Join-Path $Shot 'm0.png')); $g.Dispose(); $b.Dispose()
# 从中心逐步移动到 (300,300)
for($i=1;$i -le 80;$i++){
  $x=[int]($pt.X+512+(300-512)*$i/80); $y=[int]($pt.Y+384+(300-384)*$i/80)
  [void][W2]::SetCursorPos($x,$y); Start-Sleep -Milliseconds 22
}
Start-Sleep -Milliseconds 600
$b=New-Object Drawing.Bitmap 1024,768; $g=[Drawing.Graphics]::FromImage($b); $g.CopyFromScreen($pt.X,$pt.Y,0,0,(New-Object Drawing.Size 1024,768)); $b.Save((Join-Path $Shot 'm1.png')); $g.Dispose(); $b.Dispose()
'OK'