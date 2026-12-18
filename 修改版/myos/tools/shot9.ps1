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
 public struct RECT{public int left,top,right,bottom;}
 public struct POINT{public int X,Y;}
 public static IntPtr FindQemu(){
  IntPtr found=IntPtr.Zero;
  EnumWindows((h,l)=>{ var t=new StringBuilder(256); GetWindowText(h,t,256); if(t.ToString().Trim()=="QEMU") found=h; return true;},IntPtr.Zero);
  return found;
 }
}
"@
function Shot($path){
  $h=[QW]::FindQemu()
  if($h -eq [IntPtr]::Zero){ "no qemu window"; return }
  [QW]::SetWindowPos($h,[IntPtr](-1),40,0,0,0,3) | Out-Null
  [QW]::SetForegroundWindow($h) | Out-Null
  Start-Sleep -Milliseconds 700
  $r=New-Object QW+RECT
  [QW]::GetClientRect($h,[ref]$r) | Out-Null
  $p=New-Object QW+POINT
  [QW]::ClientToScreen($h,[ref]$p) | Out-Null
  $w=$r.right; $ht=$r.bottom
  $bmp=New-Object Drawing.Bitmap($w,$ht)
  $g=[Drawing.Graphics]::FromImage($bmp)
  $g.CopyFromScreen($p.X,$p.Y,0,0,(New-Object Drawing.Size($w,$ht)))
  $bmp.Save($path,[Drawing.Imaging.ImageFormat]::Png)
  $g.Dispose(); $bmp.Dispose()
  "shot $path ${w}x${ht}"
}
Get-Process qemu -ErrorAction SilentlyContinue | Stop-Process -Force
Start-Sleep -Seconds 1
Start-Process -FilePath 'E:\OSDev\z_tools\qemu\qemu.exe' -ArgumentList '-L','.','-m','128','-localtime','-std-vga','-hda','E:\OSDev\myos\myos.img','-boot','c' -WorkingDirectory 'E:\OSDev\z_tools\qemu'
Start-Sleep -Seconds 7
Shot 'E:\OSDev\myos\shots\b9.png'
Start-Sleep -Seconds 12
Shot 'E:\OSDev\myos\shots\d9.png'