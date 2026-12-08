@echo off
rem Starts the game with our renderer. "play.cmd old" uses the recomp's instead.
set QPR2_LIVE_ONLY=1
if /i "%~1"=="old" set QPR2_LIVE_ONLY=
rem Vulkan where the game was built with it; "set QPR2_RENDERER=d3d11" for Direct3D.
if not defined QPR2_RENDERER set QPR2_RENDERER=vulkan
rem Tell the game about every controller plugged in, for split screen.
if not defined RECOMP_USB_PADS for /f %%n in ('py -3 "%~dp0launcher.pyw" --controllers 2^>nul') do set RECOMP_USB_PADS=%%n
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0recomp\rebuild-and-run.ps1" -Mode Play
if errorlevel 1 pause
