@echo off
chcp 65001 >nul
setlocal
cd /d "%~dp0"

set QEMU=
if exist "E:\OSDev\qemu-new\qemu-system-x86_64.exe" set QEMU=E:\OSDev\qemu-new\qemu-system-x86_64.exe
if exist "C:\Program Files\qemu\qemu-system-x86_64.exe" set QEMU=C:\Program Files\qemu\qemu-system-x86_64.exe
if exist "E:\OSDev\tools\qemu-new\qemu-system-x86_64.exe" set QEMU=E:\OSDev\tools\qemu-new\qemu-system-x86_64.exe

if "%QEMU%"=="" (
  echo [!] 没找到新版 qemu-system-x86_64.exe
  echo     请先运行 install-qemu.ps1 或手动装 QEMU for Windows
  pause
  exit /b 1
)

echo [MyOS64] booting 64-bit kernel ...
"%QEMU%" ^
  -m 256 -cdrom none ^
  -drive file=myos64.img,format=raw,if=ide,index=0 ^
  -boot c ^
  -serial stdio ^
  -display sdl ^
  -no-reboot
