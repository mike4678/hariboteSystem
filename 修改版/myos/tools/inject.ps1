param([string]$Keys = '0D', [int]$Delay = 120)
Add-Type -AssemblyName System.Windows.Forms
Add-Type @"
using System;using System.Runtime.InteropServices;using System.Text;
public class KI {
  public delegate bool EnumProc(IntPtr h, IntPtr l);
  [DllImport("user32.dll")] public static extern bool EnumWindows(EnumProc cb, IntPtr l);
  [DllImport("user32.dll")] public static extern int GetClassName(IntPtr h, StringBuilder s, int n);
  [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern bool BringWindowToTop(IntPtr h);
  [DllImport("user32.dll")] public static extern IntPtr SetFocus(IntPtr h);
  [DllImport("user32.dll")] public static extern void keybd_event(byte vk, byte scan, uint flags, IntPtr extra);
  [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
  [DllImport("user32.dll")] public static extern short GetAsyncKeyState(int vk);
}
"@
$script:found = [IntPtr]::Zero
$cb = [KI+EnumProc]{ param($h, $l)
  $sb = New-Object Text.StringBuilder 256
  [void][KI]::GetClassName($h, $sb, 256)
  if ($sb.ToString() -like '*SDL*' -and [KI]::IsWindowVisible($h)) { $script:found = $h; return $false }
  return $true }
[void][KI]::EnumWindows($cb, [IntPtr]::Zero)
$h = $script:found
if ($h -eq [IntPtr]::Zero) { 'NO_WINDOW'; exit 1 }
[void][KI]::BringWindowToTop($h)
[void][KI]::SetForegroundWindow($h)
Start-Sleep -Milliseconds 300
"FG=$([KI]::GetForegroundWindow()) WANT=$h"
foreach ($k in ($Keys -split ',')) {
  $vk = [Convert]::ToByte($k, 16)
  [KI]::keybd_event($vk, 0, 0, [IntPtr]::Zero)
  Start-Sleep -Milliseconds 40
  [KI]::keybd_event($vk, 0, 2, [IntPtr]::Zero)
  Start-Sleep -Milliseconds $Delay
  "sent $k"
}
'OK'
