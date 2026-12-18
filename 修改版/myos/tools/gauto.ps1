param([string]$Img='E:\OSDev\myos\myos.img',[string]$Shot='E:\OSDev\myos\shots',[int]$Wait=18,[string]$Script='',[switch]$NoStart,[string]$QemuArgs='')
Add-Type -AssemblyName System.Windows.Forms
Add-Type -AssemblyName System.Drawing
Add-Type @"
using System;using System.Runtime.InteropServices;using System.Text;
public class GA {
  public delegate bool EnumProc(IntPtr h, IntPtr l);
  [DllImport("user32.dll")] public static extern bool EnumWindows(EnumProc cb, IntPtr l);
  [DllImport("user32.dll")] public static extern int GetClassName(IntPtr h, StringBuilder s, int n);
  [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
  [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern bool BringWindowToTop(IntPtr h);
  [DllImport("user32.dll")] public static extern bool ClientToScreen(IntPtr h, ref POINT p);
  [DllImport("user32.dll")] public static extern void mouse_event(uint f, int dx, int dy, uint d, IntPtr e);
  [DllImport("user32.dll")] public static extern bool SystemParametersInfo(uint a, uint b, int[] c, uint d);
  [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr h, IntPtr after, int x, int y, int cx, int cy, uint flags);
  [DllImport("user32.dll")] public static extern bool GetCursorPos(out POINT p);
  [StructLayout(LayoutKind.Sequential)] public struct POINT { public int X, Y; }
}
"@
$script:found=[IntPtr]::Zero
$cb=[GA+EnumProc]{ param($h,$l)
  $sb=New-Object Text.StringBuilder 256
  [void][GA]::GetClassName($h,$sb,256)
  if($sb.ToString() -like '*SDL*' -and [GA]::IsWindowVisible($h)){ $script:found=$h; return $false }
  return $true }
[void][GA]::EnumWindows($cb,[IntPtr]::Zero)
$h=$script:found
if($h -eq [IntPtr]::Zero){ 'NO_WINDOW'; exit 1 }
$pt=New-Object GA+POINT
[void][GA]::ClientToScreen($h,[ref]$pt)
"CLIENT $($pt.X),$($pt.Y)"
# 关闭指针加速，让相对位移 1:1
$old=New-Object int[] 3
[void][GA]::SystemParametersInfo(0x0003,0,$old,0)
$zero=New-Object int[] 3
[void][GA]::SystemParametersInfo(0x0004,0,$zero,0)
# 注意：绝对不要用 Cursor.Position 定位，QEMU 用相对位移累加，warp 会打乱 guest 光标
function Focus { [void][GA]::SetForegroundWindow($h); [void][GA]::BringWindowToTop($h); Start-Sleep -Milliseconds 250 }
function Rel([int]$dx,[int]$dy){ if($dx -ne 0 -or $dy -ne 0){ [GA]::mouse_event(0x0001,$dx,$dy,0,[IntPtr]::Zero); Start-Sleep -Milliseconds 30 } }
function Home { Focus; for($i=0;$i -lt 40;$i++){ Rel -100 -100 } ; Start-Sleep -Milliseconds 200 }
function MoveTo([int]$x,[int]$y){ Home; $cx=0; $cy=0
  while(($cx -ne $x) -or ($cy -ne $y)){
    $dx=$x-$cx; $dy=$y-$cy
    if($dx -gt 80){ $dx=80 }; if($dx -lt -80){ $dx=-80 }
    if($dy -gt 80){ $dy=80 }; if($dy -lt -80){ $dy=-80 }
    Rel $dx $dy; $cx+=$dx; $cy+=$dy }
  Start-Sleep -Milliseconds 200 }
function Btn([int]$down){ if($down -eq 1){ [GA]::mouse_event(0x0002,0,0,0,[IntPtr]::Zero) } else { [GA]::mouse_event(0x0004,0,0,0,[IntPtr]::Zero) }; Start-Sleep -Milliseconds 80 }
function BtnR([int]$down){ if($down -eq 1){ [GA]::mouse_event(0x0008,0,0,0,[IntPtr]::Zero) } else { [GA]::mouse_event(0x0010,0,0,0,[IntPtr]::Zero) }; Start-Sleep -Milliseconds 80 }
function Shot([string]$n){ Start-Sleep -Milliseconds 400
  $b=New-Object Drawing.Bitmap 1024,768; $g=[Drawing.Graphics]::FromImage($b)
  $g.CopyFromScreen($pt.X,$pt.Y,0,0,(New-Object Drawing.Size 1024,768))
  $b.Save((Join-Path $Shot $n),[Drawing.Imaging.ImageFormat]::Png); $g.Dispose(); $b.Dispose(); "shot $n" }
Focus
foreach($raw in ($Script -split ';')) {
  $t=$raw.Trim(); if($t -eq ''){ continue }
  $p=$t -split '\s+'
  switch($p[0]) {
    'move'   { MoveTo ([int]$p[1]) ([int]$p[2]); "move $($p[1]),$($p[2])" }
    'click'  { Btn 1; Btn 0; "click" }
    'dbl'    { Btn 1; Btn 0; Start-Sleep -Milliseconds 110; Btn 1; Btn 0; "dbl" }
    'rclick' { BtnR 1; BtnR 0; "rclick" }
    'down'   { Btn 1; "down" }
    'up'     { Btn 0; "up" }
    'drag'   { MoveTo ([int]$p[1]) ([int]$p[2]); Btn 1
               $sx=[int]$p[1]; $sy=[int]$p[2]; $ex=[int]$p[3]; $ey=[int]$p[4]
               for($k=1;$k -le 20;$k++){ Rel ([int](($ex-$sx)/20)) ([int](($ey-$sy)/20)); Start-Sleep -Milliseconds 40 }
               Start-Sleep -Milliseconds 200; Btn 0; "drag -> $ex,$ey" }
    'shot'   { Shot $p[1] }
    'sleep'  { Start-Sleep -Milliseconds ([int]$p[1]) }
    'key'    { $k=$t.Substring(4); [System.Windows.Forms.SendKeys]::SendWait($k); "key $k" }
  }
}
[void][GA]::SystemParametersInfo(0x0004,0,$old,0)
'DONE'
