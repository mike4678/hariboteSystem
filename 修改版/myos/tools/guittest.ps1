param([string]$Img='E:\OSDev\myos\myos.img',[string]$Shot='E:\OSDev\myos\shots',[int]$Gx=76,[int]$Gy=40,[int]$Gx2=0,[int]$Gy2=0,[string]$Acts='dbl',[int]$Wait=17)
$ErrorActionPreference='Continue'
Add-Type -AssemblyName System.Windows.Forms
Add-Type -AssemblyName System.Drawing
Add-Type @"
using System;using System.Runtime.InteropServices;using System.Text;
public class W {
  public delegate bool EnumProc(IntPtr h, IntPtr l);
  [DllImport("user32.dll")] public static extern bool EnumWindows(EnumProc cb, IntPtr l);
  [DllImport("user32.dll")] public static extern int GetClassName(IntPtr h, StringBuilder s, int n);
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
  [DllImport("user32.dll")] public static extern bool ClientToScreen(IntPtr h, ref POINT p);
  [DllImport("user32.dll")] public static extern void mouse_event(uint f, int dx, int dy, uint d, IntPtr e);
  [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L, T, R, B; }
  [StructLayout(LayoutKind.Sequential)] public struct POINT { public int X, Y; }
}
"@
$script:found=[IntPtr]::Zero
function Find-QemuWin {
  $script:found=[IntPtr]::Zero
  $cb=[W+EnumProc]{ param($h,$l)
    $sb=New-Object Text.StringBuilder 256
    [void][W]::GetClassName($h,$sb,256)
    if($sb.ToString() -like '*SDL*' -and [W]::IsWindowVisible($h)){ $script:found=$h; return $false }
    return $true }
  [void][W]::EnumWindows($cb,[IntPtr]::Zero)
  return $script:found
}
if(-not (Test-Path $Shot)){New-Item -ItemType Directory $Shot|Out-Null}
Get-Process qemu -ErrorAction SilentlyContinue | Stop-Process -Force
Start-Sleep -Milliseconds 800
Start-Process -FilePath 'E:\OSDev\z_tools\qemu\qemu.exe' -WorkingDirectory 'E:\OSDev\z_tools\qemu' -ArgumentList @('-L','.','-m','128','-localtime','-std-vga','-hda',$Img,'-boot','c')
Start-Sleep -Seconds $Wait
$h=Find-QemuWin
if($h -eq [IntPtr]::Zero){ 'NO_WINDOW'; exit 1 }
$pt=New-Object W+POINT
[void][W]::ClientToScreen($h,[ref]$pt)
"CLIENT $($pt.X),$($pt.Y)"
[void][W]::SetForegroundWindow($h)
Start-Sleep -Milliseconds 500
$gx0=$pt.X; $gy0=$pt.Y
function Grab([string]$n){ $b=New-Object Drawing.Bitmap 1024,768; $g=[Drawing.Graphics]::FromImage($b); $g.CopyFromScreen($gx0,$gy0,0,0,(New-Object Drawing.Size 1024,768)); $b.Save((Join-Path $Shot $n),[Drawing.Imaging.ImageFormat]::Png); $g.Dispose(); $b.Dispose() }
function MovePtr([int]$x,[int]$y){ [void][W]::SetCursorPos($gx0+$x,$gy0+$y); Start-Sleep -Milliseconds 280 }
function Clk { [W]::mouse_event(0x0002,0,0,0,[IntPtr]::Zero); Start-Sleep -Milliseconds 70; [W]::mouse_event(0x0004,0,0,0,[IntPtr]::Zero); Start-Sleep -Milliseconds 130 }
Grab 'g0.png'
if($Acts -eq 'dbl'){ MovePtr $Gx $Gy; Clk; Start-Sleep -Milliseconds 130; Clk; Start-Sleep -Milliseconds 1600; Grab 'g1.png' }
elseif($Acts -eq 'drag'){ MovePtr $Gx $Gy; [W]::mouse_event(0x0002,0,0,0,[IntPtr]::Zero); Start-Sleep -Milliseconds 300
  for($i=0;$i -lt 24;$i++){ $cx=[int]($Gx+($Gx2-$Gx)*($i+1)/24); $cy=[int]($Gy+($Gy2-$Gy)*($i+1)/24); [void][W]::SetCursorPos($gx0+$cx,$gy0+$cy); Start-Sleep -Milliseconds 100 }
  Start-Sleep -Milliseconds 300; [W]::mouse_event(0x0004,0,0,0,[IntPtr]::Zero); Start-Sleep -Milliseconds 1400; Grab 'g1.png' }
elseif($Acts -eq 'click'){ MovePtr $Gx $Gy; Clk; Start-Sleep -Milliseconds 1400; Grab 'g1.png' }
elseif($Acts -eq 'none'){ MovePtr $Gx $Gy; Start-Sleep -Milliseconds 900; Grab 'g1.png' }
'OK'