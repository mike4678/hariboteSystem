Add-Type -AssemblyName System.Drawing
Add-Type @"
using System;using System.Text;using System.Runtime.InteropServices;
public class QW{
 public delegate bool P(IntPtr h,IntPtr l);
 [DllImport("user32.dll")] public static extern bool EnumWindows(P p,IntPtr l);
 [DllImport("user32.dll")] public static extern int GetWindowText(IntPtr h,StringBuilder s,int n);
 [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr h,out RECT r);
 [DllImport("user32.dll")] public static extern bool ClientToScreen(IntPtr h,ref POINT p);
 [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
 [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr h,IntPtr a,int x,int y,int cx,int cy,uint f);
 [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr h,int n);
 [DllImport("user32.dll")] public static extern bool SetCursorPos(int x,int y);
 [DllImport("user32.dll")] public static extern void mouse_event(uint f,int dx,int dy,uint d,int e);
 [DllImport("user32.dll")] public static extern void keybd_event(byte k,byte s,uint f,int e);
 public struct RECT{public int left,top,right,bottom;}
 public struct POINT{public int X,Y;}
 public static IntPtr FindQemu(){
  IntPtr found=IntPtr.Zero;
  EnumWindows((h,l)=>{ var t=new StringBuilder(256); GetWindowText(h,t,256); if(t.ToString().Trim()=="QEMU") found=h; return true;},IntPtr.Zero);
  return found;
 }
}
"@
$script:qw = [QW]::FindQemu()
function Shot($path){
  $h=$script:qw
  if($h -eq [IntPtr]::Zero){ $script:qw=[QW]::FindQemu(); $h=$script:qw }
  if($h -eq [IntPtr]::Zero){ "no qemu window"; return }
  [QW]::ShowWindow($h,9) | Out-Null
  [QW]::SetWindowPos($h,[IntPtr](-1),0,0,0,0,0x0001) | Out-Null
  [QW]::SetForegroundWindow($h) | Out-Null
  Start-Sleep -Milliseconds 400
  $r=New-Object QW+RECT
  [QW]::GetClientRect($h,[ref]$r) | Out-Null
  $p=New-Object QW+POINT
  [QW]::ClientToScreen($h,[ref]$p) | Out-Null
  $w=$r.right; $ht=$r.bottom
  if($w -le 0 -or $ht -le 0){ "bad rect"; return }
  $bmp=New-Object Drawing.Bitmap($w,$ht)
  $g=[Drawing.Graphics]::FromImage($bmp)
  $g.CopyFromScreen($p.X,$p.Y,0,0,(New-Object Drawing.Size($w,$ht)))
  $bmp.Save($path,[Drawing.Imaging.ImageFormat]::Png)
  $g.Dispose(); $bmp.Dispose()
  "shot $path ${w}x${ht}"
}
Get-Process qemu -ErrorAction SilentlyContinue | Stop-Process -Force
Start-Sleep -Seconds 1
Start-Process -FilePath 'E:\OSDev\z_tools\qemu\qemu.exe' -ArgumentList '-L','.','-m','128','-localtime','-std-vga','-enable-audio','-hda','E:\OSDev\myos\myos.img','-boot','c' -WorkingDirectory 'E:\OSDev\z_tools\qemu'
Start-Sleep -Seconds 16
Shot 'E:\OSDev\myos\shots\v10-b1.png'
Start-Sleep -Milliseconds 500
Shot 'E:\OSDev\myos\shots\v10-b2.png'
Start-Sleep -Milliseconds 500
Shot 'E:\OSDev\myos\shots\v10-b3.png'
Start-Sleep -Milliseconds 500
Shot 'E:\OSDev\myos\shots\v10-b4.png'
Start-Sleep -Milliseconds 500
Shot 'E:\OSDev\myos\shots\v10-b5.png'
Start-Sleep -Seconds 2
Shot 'E:\OSDev\myos\shots\v10-b6.png'

