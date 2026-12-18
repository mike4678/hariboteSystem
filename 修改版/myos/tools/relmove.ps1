param([string]$Img='E:\OSDev\myos\myos.img',[string]$Shot='E:\OSDev\myos\shots',[int]$Wait=18,[string]$Acts='mv')
Add-Type -AssemblyName System.Windows.Forms
Add-Type -AssemblyName System.Drawing
Add-Type @"
using System;using System.Runtime.InteropServices;using System.Text;
public class W3 {
  public delegate bool EnumProc(IntPtr h, IntPtr l);
  [DllImport("user32.dll")] public static extern bool EnumWindows(EnumProc cb, IntPtr l);
  [DllImport("user32.dll")] public static extern int GetClassName(IntPtr h, StringBuilder s, int n);
  [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern bool ClientToScreen(IntPtr h, ref POINT p);
  [DllImport("user32.dll")] public static extern bool GetCursorPos(out POINT p);
  [DllImport("user32.dll")] public static extern void mouse_event(uint f, int dx, int dy, uint d, IntPtr e);
  [StructLayout(LayoutKind.Sequential)] public struct POINT { public int X, Y; }
}
"@
$script:found=[IntPtr]::Zero
$cb=[W3+EnumProc]{ param($h,$l)
  $sb=New-Object Text.StringBuilder 256
  [void][W3]::GetClassName($h,$sb,256)
  if($sb.ToString() -like '*SDL*' -and [W3]::IsWindowVisible($h)){ $script:found=$h; return $false }
  return $true }
[void][W3]::EnumWindows($cb,[IntPtr]::Zero)
$h=$script:found
if($h -eq [IntPtr]::Zero){ 'NO_WINDOW'; exit 1 }
$pt=New-Object W3+POINT
[void][W3]::ClientToScreen($h,[ref]$pt)
"CLIENT $($pt.X),$($pt.Y)"
# 把真实光标放到客户区中心，然后 grab
[void][W3]::SetForegroundWindow($h); Start-Sleep -Milliseconds 600
[System.Windows.Forms.Cursor]::Position = (New-Object Drawing.Point ($pt.X+512),($pt.Y+384))
Start-Sleep -Milliseconds 400
$cur=New-Object W3+POINT; [void][W3]::GetCursorPos([ref]$cur); "CURSOR $($cur.X),$($cur.Y)"
function Grab([string]$n){ $b=New-Object Drawing.Bitmap 1024,768; $g=[Drawing.Graphics]::FromImage($b); $g.CopyFromScreen($pt.X,$pt.Y,0,0,(New-Object Drawing.Size 1024,768)); $b.Save((Join-Path $Shot $n),[Drawing.Imaging.ImageFormat]::Png); $g.Dispose(); $b.Dispose() }
Grab 'r0.png'
if($Acts -eq 'mv'){ for($i=0;$i -lt 30;$i++){ [W3]::mouse_event(0x0001,-6,-5,0,[IntPtr]::Zero); Start-Sleep -Milliseconds 40 } }
elseif($Acts -eq 'mv2'){ for($i=0;$i -lt 30;$i++){ [W3]::mouse_event(0x0001,-63,-41,0,[IntPtr]::Zero); Start-Sleep -Milliseconds 60 } }
Start-Sleep -Milliseconds 700
Grab 'r1.png'
$cur2=New-Object W3+POINT; [void][W3]::GetCursorPos([ref]$cur2); "CURSOR2 $($cur2.X),$($cur2.Y)"
'OK'